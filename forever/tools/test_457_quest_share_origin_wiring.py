"""Wiring pins for TBF #457: a hand share of a both-marked quest keeps its sharer as quest giver.

A quest can be hand-shareable and pushed to the party on accept. The core writes the same pending share record for
both paths: SMSG_QUEST_CONFIRM_ACCEPT is the party offer (no giver), SMSG_QUESTGIVER_QUEST_DETAILS is a hand share
(the sharing player is the source). The bot packet hook must record which one arrived, and the share poll must pass
that origin into the host helper instead of deciding from IsPushedToPartyOnAccept() alone.

Run: python3 -m unittest forever/tools/test_457_quest_share_origin_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
AI = (ROOT / "ai/playerbot/PlayerbotAI.h").read_text()
PACKETS = (ROOT / "ai/playerbot/PlayerbotAIPackets.cpp").read_text()
ACTION = (ROOT / "ai/playerbot/strategy/actions/AcceptQuestAction.cpp").read_text()
HELPERS = (ROOT / "forever/src/host/TbQuestHelpers.h").read_text()


def check(ai=AI, packets=PACKETS, action=ACTION, helpers=HELPERS):
    if "RememberQuestShareOrigin(uint32 questId, bool partyOffer)" not in ai:
        raise AssertionError("PlayerbotAI must record which packet offered a pending share")
    if "TakeQuestShareOrigin(uint32 questId, bool& partyOffer)" not in ai:
        raise AssertionError("PlayerbotAI must expose the recorded origin to the share action")
    if "questShareOrigins" not in ai:
        raise AssertionError("PlayerbotAI must keep the packet origin with its pending-share state")

    confirm = re.search(r"case SMSG_QUEST_CONFIRM_ACCEPT:.*?RememberQuestShareOrigin\(quest, true\);.*?return;", packets, re.S)
    if not confirm:
        raise AssertionError("the confirm popup must record partyOffer=true")
    details = re.search(r"case SMSG_QUESTGIVER_QUEST_DETAILS:.*?RememberQuestShareOrigin\(quest, false\);.*?return;", packets, re.S)
    if not details:
        raise AssertionError("the quest details packet must record partyOffer=false for a pending hand share")

    if "TakeQuestShareOrigin(quest, partyOffer)" not in action:
        raise AssertionError("AcceptQuestShareAction must read the recorded packet origin")
    if not re.search(r"AcceptShareDirect\(\s*bot,\s*requester,\s*quest,\s*qInfo,\s*policyAllows,\s*partyOffer\s*\)", action):
        raise AssertionError("AcceptQuestShareAction must pass partyOffer into AcceptShareDirect")

    if "bool partyOffer = true" not in helpers:
        raise AssertionError("AcceptShareDirect must keep the old no-giver fallback when no origin was recorded")
    if "IsPushedToPartyOnAccept() && partyOffer" not in helpers:
        raise AssertionError("only a party-offer origin may use the no-giver path for a both-marked quest")


class QuestShareOriginWiring(unittest.TestCase):
    def test_the_packet_origin_reaches_the_helper(self):
        check()

    def test_old_flag_only_path_is_caught(self):
        with self.assertRaises(AssertionError):
            check(helpers=HELPERS.replace("IsPushedToPartyOnAccept() && partyOffer", "IsPushedToPartyOnAccept()"))
        with self.assertRaises(AssertionError):
            check(action=ACTION.replace("TakeQuestShareOrigin(quest, partyOffer)", "bool ignored = true"))
        with self.assertRaises(AssertionError):
            check(packets=PACKETS.replace("RememberQuestShareOrigin(quest, false);", "RememberQuestShareOrigin(quest, true);"))


if __name__ == "__main__":
    unittest.main()
