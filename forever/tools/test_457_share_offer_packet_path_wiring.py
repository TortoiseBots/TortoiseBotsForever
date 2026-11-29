"""Wiring pins for #457's live packet path: BotSession::SendPacket is where a bot sees a quest-share offer.

Earlier tests checked the playerbot packet switch, which is unreachable for these packets: a bot has no client handler
table, and BotSession::SendPacket drops every server packet. The only live signal is the native
SMSG_QUEST_GIVER_QUEST_DETAILS / SMSG_QUEST_CONFIRM_ACCEPT pair captured at the session. This test pins that path,
the two wire layouts, and the action's use of the recorded kind.

Run: python3 -m unittest forever/tools/test_457_share_offer_packet_path_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SESSION_CPP = (ROOT / "forever/src/TbBotSession.cpp").read_text()
SESSION_H = (ROOT / "forever/src/TbBotSession.h").read_text()
ACTION = (ROOT / "ai/playerbot/strategy/actions/AcceptQuestAction.cpp").read_text()
HELPERS = (ROOT / "forever/src/host/TbQuestHelpers.h").read_text()


def body(text, signature):
    start = text.index(signature)
    depth = 0
    for k in range(text.index("{", start), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[start:k + 1]
    raise AssertionError(signature)


def send_packet_body(cpp):
    return cpp[cpp.index("void BotSession::SendPacket("):cpp.index("void BotSession::CaptureCastResult(")]


def check(session_cpp=SESSION_CPP, action=ACTION, helpers=HELPERS):
    send = send_packet_body(session_cpp)
    if "packet->GetOpcode() == SMSG_QUEST_CONFIRM_ACCEPT" not in send:
        raise AssertionError("SendPacket must recognise the native party-confirm opcode")
    if "SMSG_QUEST_GIVER_QUEST_DETAILS" not in send:
        raise AssertionError("SendPacket must recognise the native quest-details opcode")
    if "SMSG_QUESTGIVER_QUEST_DETAILS" in send:
        raise AssertionError("SendPacket must use the native quest-details opcode, not the legacy compatibility value")
    if "CaptureQuestShareOffer(*packet)" not in send:
        raise AssertionError("SendPacket must capture the quest-share offer")
    if send.index("CaptureQuestShareOffer") > send.index("#if defined(TORTOISEBOTS_SLICE1)"):
        raise AssertionError("the share capture must run before the slice-only cast queue")

    capture = body(session_cpp, "void BotSession::CaptureQuestShareOffer(WorldPacket const& packet)")
    if "sp::Parse(packet.GetOpcode() == SMSG_QUEST_GIVER_QUEST_DETAILS, packet.data(), packet.size())" not in capture:
        raise AssertionError("the session must parse the native bytes with the shared parser the pure test drives")
    if "_questShareOffer = sp::AfterPacket(_questShareOffer, parsed);" not in capture:
        raise AssertionError("the record must follow AfterPacket (a share replaces it, an unreadable share packet clears it)")

    take = body(session_cpp, "uint32 BotSession::TakeQuestShareOffer(uint32 questId, ObjectGuid const& sharer)")
    if "sp::Match(_questShareOffer, questId, sharer.GetRawValue(0), sharer.GetRawValue(1))" not in take:
        raise AssertionError("the record must be matched to the pending quest AND its sharer (all 128 guid bits)")
    if "_questShareOffer = sp::Captured();" not in take:
        raise AssertionError("the record must be consumed by the answer")
    if take.index("_questShareOffer = sp::Captured();") > take.index("return SMSG_QUEST_CONFIRM_ACCEPT;"):
        raise AssertionError("the record must be consumed before the answer returns")

    if "IsPushedToPartyOnAccept" in action:
        raise AssertionError("the action must not infer the offer from the quest flag")
    if "session->TakeQuestShareOffer(questId, bot->GetPlayerSharingQuest()) == SMSG_QUEST_CONFIRM_ACCEPT" not in action:
        raise AssertionError("the action must take the record for the core's pending sharer")
    if "bot->GetSharedQuestID() == questId" not in action:
        raise AssertionError("the action must ask only for the core's pending quest")
    if "ShareOffer::PartyConfirm" not in helpers or "ShareOffer::Manual" not in helpers:
        raise AssertionError("the host helper must dispatch on the recorded ShareOffer")


class ShareOfferPacketPathWiring(unittest.TestCase):
    def test_the_live_session_path_records_the_offer(self):
        check()

    def test_old_packet_switch_path_is_rejected(self):
        bad = SESSION_CPP.replace("SMSG_QUEST_GIVER_QUEST_DETAILS", "SMSG_QUESTGIVER_QUEST_DETAILS")
        with self.assertRaises(AssertionError):
            check(session_cpp=bad)
        with self.assertRaises(AssertionError):
            check(session_cpp=SESSION_CPP.replace("CaptureQuestShareOffer(*packet);", ""))
        with self.assertRaises(AssertionError):
            check(action=ACTION.replace("bot->GetPlayerSharingQuest()", "ObjectGuid::Empty"))
        with self.assertRaises(AssertionError):
            check(session_cpp=SESSION_CPP.replace("_questShareOffer = sp::Captured();   // consumed", "// not consumed"))

    def test_the_parser_reads_the_core_packed_guid(self):
        # Review of 074a7d9c3 (high): ForeverCore's packed ObjectGuid has a two-byte mask and up to 16 payload bytes.
        pure = (ROOT / "forever/src/host/TbQuestShareOfferPure.h").read_text()
        self.assertIn("std::uint16_t const mask = std::uint16_t(data[pos] | (std::uint16_t(data[pos + 1]) << 8));", pure)
        self.assertIn("for (unsigned i = 0; i < 16; ++i)", pure)
        self.assertIn("if ((mask & 0x8000u) == 0)", pure)
        self.assertNotIn("std::uint8_t const mask = data[pos++];", pure)


if __name__ == "__main__":
    unittest.main()
