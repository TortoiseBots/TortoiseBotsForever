#!/usr/bin/env python3
"""Wiring pins for the alt-bot guild invite and charter answer (TBF #359).

No build, no network, no core. The pure decisions are compiled and run here, the core calls are pinned in
the source text:

  1 the pure test builds and passes (owner accepted, stranger, no-owner, wrong guild, in-guild, charter rules)
  2 TortoiseBots.World.AltGuildAccept is read with a false fallback and the template ships 0
  3 the session copies only SMSG_GUILD_INVITE and SMSG_PETITION_SHOW_SIGNATURES, only while its sink is on,
    and takes no game action in SendPacket
  4 the sink is on for owned bots only (login and config reload) and the tick is called for owned bots only
  5 the free-pool guild tick keeps its `freePool` gate (bot.free && !bot.owned)
  6 the parser reads the guild invite fields in the core's GuildInvite::Write order
  7 the action runs through the guild seams and the owner tests (Battle.net account, invited guild id, petition owner)
  8 the offers are forgotten on both logout paths
  9 the two owner whisper keys are in the text catalog
 10 the unported "incoming: guild and petition" row is gone
 11 the user-facing docs name the switch and the alt behaviour
 12 the offer the player sends is read at the queued client packet's read position (the live packet order), and the
    offered charter's two guids come out of that packet
 13 charter offers are kept per charter item, each with its own sender proof, so an unrelated offer cannot discard a
    pending one; the pending set is bounded and an offer goes with its expired or evicted proof

Run:
  python3 -m unittest forever/tools/test_alt_guild_wiring.py
  python3 forever/tools/test_alt_guild_wiring.py
  python3 forever/tools/test_alt_guild_wiring.py --mutate

--mutate runs the same checks against each injected defect and expects every one to fail.
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE_H = ROOT / "forever/src/host/TbHostAltGuildPure.h"
HOST_H = ROOT / "forever/src/host/TbHostAltGuild.h"
HOST_CPP = ROOT / "forever/src/host/TbHostAltGuild.cpp"
PURE_TEST = ROOT / "forever/tools/test_alt_guild_pure.cpp"
OFFER_TEST = ROOT / "forever/tools/test_alt_guild_offer.cpp"
OFFER_FAKES = ROOT / "forever/tools/alt_guild_fakes"
SESSION_H = ROOT / "forever/src/TbBotSession.h"
SESSION_CPP = ROOT / "forever/src/TbBotSession.cpp"
SCRIPTS = ROOT / "forever/src/TbScripts.cpp"
BOTMGR = ROOT / "forever/src/TbBotMgr.cpp"
CONF = ROOT / "forever/conf/tortoisebots.conf.dist"
CATALOG = ROOT / "forever/src/host/TbTextCatalog.h"
UNPORTED_MD = ROOT / "forever/docs/UNPORTED.md"
UNPORTED_H = ROOT / "ai/playerbot/UnportedFeatures.h"
UNPORTED_CPP = ROOT / "forever/src/host/TbUnported.cpp"
SOCIAL = ROOT / "docs/world/social.md"
SETTINGS = ROOT / "docs/server/settings/world-population.md"
FEATURES = ROOT / "docs/play/features.md"

MUTATE = "--mutate" in sys.argv or os.environ.get("ALTGUILD_MUTATE") == "1"

NAMES = {
    "pure_h": PURE_H,
    "host_h": HOST_H,
    "host_cpp": HOST_CPP,
    "session_h": SESSION_H,
    "session_cpp": SESSION_CPP,
    "scripts": SCRIPTS,
    "botmgr": BOTMGR,
    "conf": CONF,
    "catalog": CATALOG,
    "unported_md": UNPORTED_MD,
    "unported_h": UNPORTED_H,
    "unported_cpp": UNPORTED_CPP,
    "social": SOCIAL,
    "settings": SETTINGS,
    "features": FEATURES,
}


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def strip_comments(text):
    return re.sub(r"//[^\n]*", "", text)


# The core's GuildInvite::Write, copied from GuildPackets.cpp (the packet this module reads back). The fixture
# proves the order the parser below must follow; it is data, not a live read of the core.
GUILD_WRITE_FIXTURE = """
    _worldPacket << SizedString::BitsSize<6>(InviterName);
    _worldPacket << SizedString::BitsSize<9>(InviterSurname);
    _worldPacket << SizedString::BitsSize<7>(GuildName);
    _worldPacket << SizedString::BitsSize<7>(OldGuildName);
    _worldPacket.FlushBits();
    _worldPacket << uint32(InviterVirtualRealmAddress);
    _worldPacket << uint32(GuildVirtualRealmAddress);
    _worldPacket << GuildGUID;
    _worldPacket << uint32(OldGuildVirtualRealmAddress);
    _worldPacket << OldGuildGUID;
    _worldPacket << uint32(EmblemStyle);
    _worldPacket << uint32(EmblemColor);
    _worldPacket << uint32(BorderStyle);
    _worldPacket << uint32(BorderColor);
    _worldPacket << uint32(Background);
    _worldPacket << int32(AchievementPoints);
    _worldPacket << SizedString::Data(InviterName);
    _worldPacket << SizedString::Data(InviterSurname);
    _worldPacket << SizedString::Data(GuildName);
    _worldPacket << SizedString::Data(OldGuildName);
"""

FIXTURE_FIELDS = (
    "BitsSize<6>(InviterName)",
    "BitsSize<9>(InviterSurname)",
    "BitsSize<7>(GuildName)",
    "BitsSize<7>(OldGuildName)",
    "InviterVirtualRealmAddress",
    "GuildVirtualRealmAddress",
    "GuildGUID",
    "OldGuildVirtualRealmAddress",
    "OldGuildGUID",
    "EmblemStyle",
    "EmblemColor",
    "BorderStyle",
    "BorderColor",
    "Background",
    "AchievementPoints",
    "Data(InviterName)",
    "Data(InviterSurname)",
    "Data(GuildName)",
    "Data(OldGuildName)",
)

# The same fields in the parser, in the same order: four bit lengths, the fixed fields, then the four strings.
PARSER_FIELDS = (
    "ReadBits(6)",
    "ReadBits(9)",
    "ReadBits(7)",
    "ReadBits(7)",
    ">> inviterRealm",
    ">> guildRealm",
    ">> guildGuid",
    ">> oldGuildRealm",
    ">> oldGuildGuid",
    ">> emblemStyle",
    ">> emblemColor",
    ">> borderStyle",
    ">> borderColor",
    ">> background",
    ">> achievementPoints",
    "ReadString(inviterNameLen)",
    "ReadString(inviterSurnameLen)",
    "ReadString(guildNameLen)",
    "ReadString(oldGuildNameLen)",
)


def check(src):
    code_session_cpp = strip_comments(src["session_cpp"])
    code_botmgr = strip_comments(src["botmgr"])
    code_host_cpp = strip_comments(src["host_cpp"])
    code_host_h = strip_comments(src["host_h"])

    # ---- 2: the switch, off by default ----
    if 'GetBoolDefault("TortoiseBots.World.AltGuildAccept", false)' not in code_host_cpp:
        raise AssertionError("LoadConfig must read TortoiseBots.World.AltGuildAccept with a false fallback")
    if re.search(r"^TortoiseBots\.World\.AltGuildAccept = 0$", src["conf"], re.M) is None:
        raise AssertionError("the template must set TortoiseBots.World.AltGuildAccept = 0 (the code fallback)")
    if "tbhost::altguild::LoadConfig();" not in code_botmgr:
        raise AssertionError("BotMgr::LoadConfig must load the alt guild service")
    load = code_host_cpp.split("void LoadConfig()", 1)
    if len(load) != 2:
        raise AssertionError("the host must load its switch")
    load_body = load[1].split("\n}", 1)[0]
    if "slots.charters.clear();" not in load_body:
        raise AssertionError("turning the switch off must drop any pending offer (slots.charters.clear();)")
    # The invite slots are shared with pool bots and hires: the switch must not drop their party invites. An owned
    # alt's invite goes when BotMgr turns its sink off (SetGuildOfferSink(false) forgets the bot's captured sender).
    if "slots.invites.clear();" in load_body:
        raise AssertionError("the alt switch must not clear every bot's invite slot (pool bots and hires share it)")
    sink = code_session_cpp.split("void BotSession::SetGuildOfferSink(bool on)", 1)
    if len(sink) != 2 or "tbhost::altguild::ForgetGuildInvite(_characterGuid);" not in sink[1].split("\nvoid ", 1)[0]:
        raise AssertionError("turning a bot's guild sink off must drop its captured invite sender")
    if "bool Enabled();" not in code_host_h or "void LoadConfig();" not in code_host_h:
        raise AssertionError("the host header must declare LoadConfig() and Enabled()")

    # ---- 3: the session copies the two opcodes and acts nowhere ----
    body = code_session_cpp.split("void BotSession::SendPacket", 1)
    if len(body) != 2:
        raise AssertionError("TbBotSession.cpp lost BotSession::SendPacket")
    body = body[1].split("void BotSession::CaptureCastResult", 1)[0]
    for needle in ("_guildOfferSink.load(std::memory_order_relaxed)", "SMSG_GUILD_INVITE",
                   "SMSG_PETITION_SHOW_SIGNATURES", "tbhost::altguild::NoteGuildInvite(",
                   "tbhost::altguild::NotePetitionOffer("):
        if needle not in body:
            raise AssertionError("SendPacket must forward the guild offers (%s)" % needle)
    if body.index("NoteGuildInvite") > body.index("_castResultSink"):
        raise AssertionError("the guild offer capture must come before the cast-result test")
    for forbidden in ("AcceptInvite(", "DeclineInvite(", "SignPetition("):
        if forbidden in body:
            raise AssertionError("SendPacket must take no game action (%s)" % forbidden)
    if "_guildOfferSink" not in code_session_cpp:
        raise AssertionError("the guild sink must be gated in SendPacket")
    if "std::atomic<bool> _guildOfferSink" not in src["session_h"]:
        raise AssertionError("BotSession must hold an atomic guild offer sink")
    if "void SetGuildOfferSink(bool on)" not in src["session_h"]:
        raise AssertionError("BotSession must expose SetGuildOfferSink")
    if "SMSG_GUILD_INVITE" in body and "SMSG_PETITION_SHOW_SIGNATURES" not in body:
        raise AssertionError("the petition opcode must be captured too")

    # ---- 4: owned bots only, at login and on a config reload ----
    if "bot.session->SetGuildOfferSink(tbhost::altguild::Enabled());" not in code_botmgr:
        raise AssertionError("a login must turn the sink on for an owned bot when the key is on")
    if "SetGuildOfferSink(entry.second.owned ? tbhost::altguild::Enabled() : _guildsEnabled)" not in code_botmgr:
        raise AssertionError("a config reload must re-apply the sink from the owned flag (a pool bot's or hire's behind the guild key)")
    if "if (bot.owned)\n            tbhost::altguild::Tick(me);" not in code_botmgr:
        raise AssertionError("the update must tick the alt guild service for owned bots only")
    update = code_botmgr.split("void BotMgr::Update(uint32 diff)", 1)
    if len(update) != 2:
        raise AssertionError("TbBotMgr.cpp lost BotMgr::Update")
    update_body = update[1].split("\nvoid ", 1)[0]
    if update_body.index("tbhost::altguild::Tick(me);") > update_body.index("engine::Tick(bot.brain.get(), aiElapsed);"):
        raise AssertionError("the alt guild tick must run before the engine step")
    if "if (freePool)\n            tbhost::altguild::Tick" in update_body:
        raise AssertionError("pool bots must not reach the alt guild service")

    # ---- 5: the free-pool path is untouched ----
    if "if (_guildsEnabled && freePool)\n            tbhost::guildjoin::TickFreeBotGuild(me, _guildFormingEnabled);" not in code_botmgr:
        raise AssertionError("the free-pool guild tick and its gate must stay as they are")
    if "bool const freePool = bot.free && !bot.owned;" not in code_botmgr:
        raise AssertionError("the pool gate must stay bot.free && !bot.owned")
    if "if (bot.owned)\n            tbhost::guildjoin::TickFreeBotGuild" in code_botmgr:
        raise AssertionError("owned alts must not run the free-pool guild tick")

    # ---- 6: the parser follows the core's Write order ----
    parser = code_host_h.split("ParseGuildInvite", 1)
    if len(parser) != 2:
        raise AssertionError("the host must parse the guild invite packet")
    parser = parser[1].split("ParsePetitionOffer", 1)[0]
    pos = 0
    for token in PARSER_FIELDS:
        found = parser.find(token, pos)
        if found < 0:
            raise AssertionError("the guild invite parser is missing %s in the core's Write order" % token)
        pos = found + len(token)
    pos = 0
    for token in FIXTURE_FIELDS:
        found = GUILD_WRITE_FIXTURE.find(token, pos)
        if found < 0:
            raise AssertionError("the fixture lost %s" % token)
        pos = found + len(token)
    if len(PARSER_FIELDS) != len(FIXTURE_FIELDS):
        raise AssertionError("the parser does not cover every written field")
    if "catch (ByteBufferException const&)" not in parser:
        raise AssertionError("a malformed guild invite packet must be caught")
    if "ParsePetitionOffer" not in code_host_h or "ObjectGuid& item" not in code_host_h:
        raise AssertionError("the host must parse the petition offer item and owner")
    if "try" not in code_host_h.split("ParsePetitionOffer", 1)[1].split("}", 1)[0]:
        raise AssertionError("a malformed petition offer packet must be caught")

    # ---- 7: the action goes through the guild seams and the owner tests ----
    if "DecideInvite(" not in code_host_cpp or "DecideCharter(" not in code_host_cpp:
        raise AssertionError("the decisions must come from the pure header")
    for seam in ("guild::AcceptInvite(", "guild::DeclineInvite(", "guild::SignPetition("):
        if seam not in code_host_cpp:
            raise AssertionError("the action must use %s" % seam)
    if "InviteAcceptable(" not in code_host_cpp:
        raise AssertionError("the invite must pass the team/member-limit rule")
    if "GetBattlenetAccountId()" not in code_host_cpp:
        raise AssertionError("the inviter must be tested by Battle.net account")
    if "GetGuildIdInvited()" not in code_host_cpp:
        raise AssertionError("the accepted guild must be the id the core invited to")
    if "BotMgr::Instance().OwnerBnetOf(bot->GetGUID())" not in code_host_cpp:
        raise AssertionError("the alt's owner must be the Battle.net account that owns its character")
    if "AddingOwnerBnetOf(" in code_host_cpp or "IsAutonomous(" in code_host_cpp:
        raise AssertionError("the account that added the alt (a GameMaster's, perhaps) must never authorise it")
    if "FindConnectedPlayerByName(" not in code_host_cpp:
        raise AssertionError("the inviter name must be resolved on the world thread")
    if "OwnerGuid" not in code_host_cpp:
        raise AssertionError("the petition owner must be re-checked")
    if "tbhost::guild::AcceptInvite(" in src["session_cpp"]:
        raise AssertionError("the session must not call the guild seam")
    for forbidden in ("CharacterDatabase", "WorldDatabase", "QueryResult", "compat/"):
        if forbidden in src["host_h"] or forbidden in src["host_cpp"]:
            raise AssertionError("the alt guild service must not use %s" % forbidden)

    # ---- 7b: a charter is signed only when the owner offered it ----
    # The signature-list packet names no sender, so the capture records the offering session (the core's packet hook)
    # and the charter handler requires that proof: same charter, the owner's own character, moments old.
    if "tbhost::altguild::OnPacket(session, packet);" not in strip_comments(src["scripts"]):
        raise AssertionError("ServerScript::OnPacketReceive must record who offered a charter")
    if "void OnPacket(WorldSession* session, WorldPacket const& packet);" not in code_host_h:
        raise AssertionError("the host header must declare the packet hook")
    if "packet.GetOpcode() != CMSG_OFFER_PETITION" not in code_host_cpp:
        raise AssertionError("OnPacket must read the charter offer opcode only")
    if "session->GetBattlenetAccountId() == ownerBnet" not in code_host_cpp:
        raise AssertionError("the offering session's Battle.net account must be the alt owner's")
    if "petition->OwnerGuid == offerer->GetGUID()" not in code_host_cpp:
        raise AssertionError("the offer must name the petition owner's own character")
    if "proof.sender == offer.owner" not in code_host_cpp:
        raise AssertionError("the signature must pair with the proof of the same sender and charter")
    if "CharterProofFresh(nowMs, proof.atMs)" not in code_host_cpp:
        raise AssertionError("an old offer proof must not sign a later signature list")
    if "facts.offered" not in code_host_cpp:
        raise AssertionError("the charter decision must receive the offer proof")
    if "ReplacesProof(authorized, storedAuthorized)" not in code_host_h:
        raise AssertionError("a request that cannot authorise must leave the owner's stored proof alone")
    if len(re.findall(r"slots\.charters\.erase\(key\);", code_host_cpp)) != 1:
        raise AssertionError("a logout must forget the alt's offer proofs too")

    # ---- 7b-2: charter offers are kept per charter, never in one slot ----
    # An unrelated offer arriving before the owner's is answered must not discard it: the offer and its proof are
    # keyed by the charter item, the list is only kept when its proof exists, and the burst is bounded.
    note = code_host_h.split("inline void NotePetitionOffer", 1)
    if len(note) != 2:
        raise AssertionError("the host must keep the petition offer slot")
    note_body = note[1].split("inline bool TakeGuildInvite", 1)[0]
    if "std::uint64_t const key = offer.item.GetRawValue(0);" not in note_body:
        raise AssertionError("the charter offer must be keyed by its charter item")
    if "pending->second.offers[key] = offer;" not in note_body:
        raise AssertionError("the charter offer must replace only its own charter's record")
    take = code_host_h.split("inline bool TakePetitionOffer", 1)
    if len(take) != 2:
        raise AssertionError("the host must take a charter offer slot")
    take_body = take[1].split("} // namespace altguild", 1)[0]
    if "proof = p->second;" not in take_body or "pending->second.proofs.erase(p);" not in take_body:
        raise AssertionError("each offer must pair with the proof of its own charter")
    if "kMaxPendingCharterOffers" not in code_host_h:
        raise AssertionError("a burst of charter offers must stay bounded")
    if "pending.offers.erase(it->first);" not in code_host_h or "pending.offers.erase(victim->first);" not in code_host_h:
        raise AssertionError("an offer must go with its proof when the proof expires or is dropped")

    # ---- 7c: the offer is read where the core's own Read() reads it ----
    # CMSG_OFFER_PETITION is a queued client packet: the four opcode bytes are still the buffer's first bytes and
    # the read position already sits past them (WorldSocket::ReadDataHandler), so the hook must not rewind the copy
    # to byte 0 — there the opcode reads as a guid mask without a type byte and the offer is silently dropped.
    if "ParseClientOffer(packet, item, target)" not in code_host_cpp:
        raise AssertionError("OnPacket must read the offer with the queued packet's read position")
    client_offer = code_host_h.split("inline bool ParseClientOffer", 1)
    if len(client_offer) != 2:
        raise AssertionError("the host must parse the client offer")
    client_offer_body = client_offer[1].split("inline bool ParseGuildInvite", 1)[0]
    if "rpos(0)" in client_offer_body:
        raise AssertionError("the client offer is read at the packet's read position, never rewound to byte 0")
    if "in.rpos() == 0" not in client_offer_body or "in.rpos() >= in.size()" not in client_offer_body:
        raise AssertionError("a packet whose payload position was never set must be refused")
    if "catch (ByteBufferException const&)" not in client_offer_body:
        raise AssertionError("a malformed offer packet must be caught")

    # ---- 7d: a core invite with no queue behind it is cleared, never left blocking the owner ----
    if "StrandedInvite(" not in code_host_cpp or "ClearStrandedInvite(" not in code_host_cpp:
        raise AssertionError("the tick must clear a stranded core invite")
    if "\n    ClearStrandedInvite(bot, haveInvite);" not in code_host_cpp:
        raise AssertionError("every tick must reconcile the alt's core invite against the queue")
    if "bot->GetGuildIdInvited() != 0" not in code_host_cpp:
        raise AssertionError("the stranded case is the core's own pending invite id")

    # ---- 8: forget on both logout paths ----
    if code_botmgr.count("tbhost::altguild::Forget(") != 2:
        raise AssertionError("both logout paths must forget the alt's offers")
    if "void Forget(ObjectGuid bot);" not in code_host_h:
        raise AssertionError("the host header must declare Forget")

    # ---- 9: the owner whisper keys ----
    catalog = src["catalog"]
    for key, text in (("tb_alt_guild_joined", "Joined {1}."), ("tb_alt_charter_signed", "Signed your charter.")):
        row = re.search(r'\{\s*"%s"\s*,\s*\{\s*"%s"' % (re.escape(key), re.escape(text)), catalog)
        if row is None:
            raise AssertionError("the text catalog lacks %s (%s)" % (key, text))
    for key in ("tb_alt_guild_joined", "tb_alt_charter_signed"):
        if "tbtext::Whisper(" not in code_host_cpp or key not in code_host_cpp:
            raise AssertionError("the alt must whisper its owner the %s line" % key)

    # ---- 10: the unported row is gone ----
    if "incoming: guild and petition" in src["unported_md"]:
        raise AssertionError("UNPORTED.md must drop the guild and petition row")
    if "IncomingGuildPetition" in src["unported_h"] or "IncomingGuildPetition" in src["unported_cpp"]:
        raise AssertionError("the unported enum and its handler mapping must lose the guild and petition row")

    # ---- 11: the player-facing docs ----
    if "TortoiseBots.World.AltGuildAccept" not in src["social"]:
        raise AssertionError("docs/world/social.md must name the switch")
    if "alt" not in src["social"].lower() or "charter" not in src["social"].lower():
        raise AssertionError("docs/world/social.md must describe the alt behaviour")
    if "TortoiseBots.World.AltGuildAccept" not in src["settings"]:
        raise AssertionError("the settings table must list the switch")
    if "AltGuildAccept" not in src["features"]:
        raise AssertionError("docs/play/features.md must list the feature")


class AltGuildWiring(unittest.TestCase):
    def setUp(self):
        self.src = {name: read(path) for name, path in NAMES.items()}

    def test_pure_decisions(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_alt_guild_pure"
            build = subprocess.run(
                ["g++", "-std=c++17", "-I.", "-Iforever/src", str(PURE_TEST.relative_to(ROOT)), "-o", str(exe)],
                cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stderr)

    def test_offer_packet(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_alt_guild_offer"
            build = subprocess.run(
                ["g++", "-std=c++17", "-I" + str(OFFER_FAKES.relative_to(ROOT)), "-Iforever/src", "-I.",
                 str(OFFER_TEST.relative_to(ROOT)), "-o", str(exe)],
                cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stderr)
            self.assertIn("offer packet: PASS", ran.stdout)

    def test_wiring_intact(self):
        check(self.src)

    def test_pure_header_is_core_free(self):
        includes = re.findall(r'#include\s+([<"])([^>"]+)', self.src["pure_h"])
        for bracket, name in includes:
            self.assertNotEqual(bracket, '"', "TbHostAltGuildPure.h must stay core-free (included %s)" % name)

    def test_mutations_fail(self):
        mutations = [
            ("conf", self.src["conf"].replace("TortoiseBots.World.AltGuildAccept = 0", "TortoiseBots.World.AltGuildAccept = 1")),
            ("session_cpp", self.src["session_cpp"].replace("tbhost::altguild::NoteGuildInvite(_characterGuid, *packet);", "")),
            ("session_cpp", self.src["session_cpp"].replace("_guildOfferSink.load(std::memory_order_relaxed)",
                                                             "true")),
            ("botmgr", self.src["botmgr"].replace("if (bot.owned)\n            tbhost::altguild::Tick(me);",
                                                   "if (bot.free)\n            tbhost::altguild::Tick(me);")),
            ("botmgr", self.src["botmgr"].replace("bot.session->SetGuildOfferSink(tbhost::altguild::Enabled());",
                                                   "bot.session->SetGuildOfferSink(true);")),
            ("botmgr", self.src["botmgr"].replace("SetGuildOfferSink(entry.second.owned ? tbhost::altguild::Enabled() : _guildsEnabled)",
                                                   "SetGuildOfferSink(tbhost::altguild::Enabled())")),
            ("host_cpp", self.src["host_cpp"].replace("slots.charters.clear();", "slots.charters.clear();\n        slots.invites.clear();")),
            ("session_cpp", self.src["session_cpp"].replace("tbhost::altguild::ForgetGuildInvite(_characterGuid);", "")),
            ("host_cpp", self.src["host_cpp"].replace("slots.charters.clear();", "")),
            ("host_cpp", self.src["host_cpp"].replace("guild::DeclineInvite(", "guild::LeaveGuild(")),
            ("host_cpp", self.src["host_cpp"].replace("DecideCharter(", "DecideInvite(")),
            ("host_cpp", self.src["host_cpp"].replace("BotMgr::Instance().OwnerBnetOf(bot->GetGUID())",
                                                      "BotMgr::Instance().AddingOwnerBnetOf(bot->GetGUID())")),
            ("scripts", self.src["scripts"].replace("tbhost::altguild::OnPacket(session, packet);", "")),
            ("host_cpp", self.src["host_cpp"].replace("packet.GetOpcode() != CMSG_OFFER_PETITION", "false")),
            ("host_cpp", self.src["host_cpp"].replace("proof.sender == offer.owner &&", "")),
            ("host_cpp", self.src["host_cpp"].replace("CharterProofFresh(nowMs, proof.atMs)", "true")),
            ("host_h", self.src["host_h"].replace("if (!ReplacesProof(authorized, storedAuthorized))", "if (false)")),
            ("host_h", self.src["host_h"].replace("pending->second.offers[key] = offer;", "pending->second.offers[0] = offer;")),
            ("host_h", self.src["host_h"].replace("pending.offers.erase(it->first);", "")),
            ("host_cpp", self.src["host_cpp"].replace("\n    ClearStrandedInvite(bot, haveInvite);", "")),
            ("host_h", self.src["host_h"].replace("in >> item >> target;", "in.rpos(0);\n        in >> item >> target;")),
            ("host_h", self.src["host_h"].replace("in.rpos() == 0 || in.rpos() >= in.size()", "false")),
            ("host_h", self.src["host_h"].replace("ReadBits(6)", "ReadBits(5)")),
            ("catalog", self.src["catalog"].replace('"tb_alt_charter_signed"', '"tb_alt_charter_signed_x"')),
            ("unported_md", self.src["unported_md"] + "\n| incoming: guild and petition | guild invite and petition signature packets |\n"),
            ("unported_h", self.src["unported_h"].replace("X(IncomingTaxi,", "X(IncomingGuildPetition, \"incoming: guild and petition\", \"x\") \\\n    X(IncomingTaxi,")),
            ("social", self.src["social"].replace("TortoiseBots.World.AltGuildAccept", "TortoiseBots.World.AltGuild")),
        ]
        for name, mutated in mutations:
            mutated_src = dict(self.src)
            mutated_src[name] = mutated
            with self.assertRaises(AssertionError, msg="mutation not caught: %s" % name):
                check(mutated_src)


def main():
    if MUTATE:
        # The runner from the suite: every mutated source must fail the same check it passes here.
        case = AltGuildWiring("test_mutations_fail")
        case.setUp()
        case.test_mutations_fail()
        print("alt guild wiring mutations: all caught")
        return 0
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(AltGuildWiring)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
