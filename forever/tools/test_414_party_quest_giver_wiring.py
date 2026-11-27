"""Wiring pins for TBF #414: a bot confirming a shared party quest passes no quest giver.

The core's own confirm handler (WorldSession::HandleQuestConfirmAccept) matches the popup to the pending share, clears
it, then calls AddQuestAndCheckCompletion(quest, nullptr) on purpose, so a quest start script does not run a second time
with the sharing player as its source. The bot's PARTY_ACCEPT popup must take the quest the same way: through the host
helper, with no giver, and AddQuest must be the only place the quest's source spell is cast.

Run: python3 -m unittest forever/tools/test_414_party_quest_giver_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HELPERS = (ROOT / "forever/src/host/TbQuestHelpers.h").read_text()
ACCEPT = (ROOT / "ai/playerbot/strategy/actions/AcceptQuestAction.cpp").read_text()

HELPER_SIGNATURE = "inline ShareConfirm ConfirmPartyAccept(Player* bot, Quest const* quest)"
ACTION_SIGNATURE = "bool ConfirmQuestAction::Execute(Event& event)"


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


def before(haystack, first, second, why):
    if first not in haystack or second not in haystack or haystack.index(first) > haystack.index(second):
        raise AssertionError(why)


def check_helper_takes_without_giver(text):
    helper = body(text, HELPER_SIGNATURE)
    if not re.search(r"bot->AddQuestAndCheckCompletion\(\s*quest,\s*nullptr\s*\)", helper):
        raise AssertionError("the party-confirm helper must take the quest with no quest giver")
    if "requester" in helper:
        raise AssertionError("the party-confirm helper must not receive or pass the sharing player as giver")


def check_helper_matches_and_clears_the_pending_share(text):
    helper = body(text, HELPER_SIGNATURE)
    if not re.search(r"bot->GetPlayerSharingQuest\(\)\.IsEmpty\(\)", helper):
        raise AssertionError("a confirmation needs a pending sharer")
    if not re.search(r"bot->GetSharedQuestID\(\)\s*!=\s*quest->GetQuestId\(\)", helper):
        raise AssertionError("a confirmation must match the pending share's quest id")
    if not re.search(r"bot->ClearQuestSharingInfo\(\)", helper):
        raise AssertionError("a confirmed share must clear the bot's pending share record")
    if not re.search(r"IsInSameRaidWith", helper) or not re.search(r"IsActiveQuest", helper):
        raise AssertionError("the sharer must still be in the raid and on the quest, as the core requires")
    before(helper, "FindPlayer", "ClearQuestSharingInfo",
           "capture the sharer before clearing the share record")
    before(helper, "ClearQuestSharingInfo", "bot->AddQuestAndCheckCompletion",
           "clear the pending share before taking the quest, as the core does")


def check_helper_casts_the_source_spell_once(text):
    helper = body(text, HELPER_SIGNATURE)
    if "GetSrcSpell" in helper or "CastSpell" in helper:
        raise AssertionError("AddQuest already applies the quest source spell; the helper must not cast it again")


def check_action_uses_the_helper(text):
    action = body(text, ACTION_SIGNATURE)
    if re.search(r"AddQuest\s*\(\s*qInfo\s*,\s*requester\s*\)", action):
        raise AssertionError("the party-confirm action must not pass the sharing player as quest giver")
    if not re.search(r"tbhost::quest::ConfirmPartyAccept\(\s*bot,\s*qInfo\s*\)", action):
        raise AssertionError("the party-confirm action must take the quest through the host helper")
    if re.search(r"bot->CanTakeQuest\s*\(\s*qInfo", action):
        raise AssertionError("take checks in the action run before the helper, so a failure leaves the share pending")
    if "GetSrcSpell" in action or "CastSpell" in action:
        raise AssertionError("the party-confirm action must not cast the quest source spell; AddQuest applies it once")


class PartyQuestGiverWiring(unittest.TestCase):
    def test_host_helper_confirms_without_a_giver(self):
        self.assertIn(HELPER_SIGNATURE, HELPERS)
        check_helper_takes_without_giver(HELPERS)

    def test_host_helper_clears_the_pending_share(self):
        check_helper_matches_and_clears_the_pending_share(HELPERS)

    def test_host_helper_casts_the_source_spell_once(self):
        check_helper_casts_the_source_spell_once(HELPERS)

    def test_confirm_action_goes_through_the_helper(self):
        check_action_uses_the_helper(ACCEPT)

    def test_mutation_passes_the_giver_again(self):
        with self.assertRaises(AssertionError):
            check_helper_takes_without_giver(
                HELPERS.replace(
                    "bot->AddQuestAndCheckCompletion(quest, nullptr)",
                    "bot->AddQuestAndCheckCompletion(quest, bot->GetPlayerSharingQuest())",
                )
            )
        with self.assertRaises(AssertionError):
            check_action_uses_the_helper(
                ACCEPT.replace(
                    "tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, qInfo);",
                    "bot->AddQuest( qInfo, requester );\n"
                    "    tbhost::quest::ShareConfirm const confirm = tbhost::quest::ShareConfirm::Taken;",
                )
            )
        with self.assertRaises(AssertionError):
            check_action_uses_the_helper(
                ACCEPT.replace(
                    "tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, qInfo);",
                    "if (!bot->CanTakeQuest(qInfo, false))\n        return false;\n"
                    "    tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, qInfo);",
                )
            )

        with self.assertRaises(AssertionError):
            check_action_uses_the_helper(
                ACCEPT.replace(
                    "tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, qInfo);",
                    "tbhost::quest::ShareConfirm const confirm = tbhost::quest::ConfirmPartyAccept(bot, qInfo);\n"
                    "    if (qInfo->GetSrcSpell() > 0)\n"
                    "        bot->CastSpell(bot, qInfo->GetSrcSpell(), true);",
                )
            )

    def test_mutation_leaves_the_share_pending(self):
        with self.assertRaises(AssertionError):
            check_helper_matches_and_clears_the_pending_share(
                HELPERS.replace("bot->ClearQuestSharingInfo();", "")
            )
        with self.assertRaises(AssertionError):
            check_helper_matches_and_clears_the_pending_share(
                HELPERS.replace("bot->GetSharedQuestID() != quest->GetQuestId()", "false")
            )
        with self.assertRaises(AssertionError):
            check_helper_matches_and_clears_the_pending_share(
                HELPERS.replace(
                    "Player* sharer = ObjectAccessor::FindPlayer(bot->GetPlayerSharingQuest());\n"
                    "    bot->ClearQuestSharingInfo();",
                    "bot->ClearQuestSharingInfo();\n"
                    "    Player* sharer = ObjectAccessor::FindPlayer(bot->GetPlayerSharingQuest());",
                )
            )

    def test_mutation_casts_the_source_spell_twice(self):
        with self.assertRaises(AssertionError):
            check_helper_casts_the_source_spell_once(
                HELPERS.replace(
                    "bot->AddQuestAndCheckCompletion(quest, nullptr);",
                    "bot->AddQuestAndCheckCompletion(quest, nullptr);\n"
                    "    if (quest->GetSrcSpell() > 0)\n"
                    "        bot->CastSpell(bot, quest->GetSrcSpell(), true);",
                )
            )


if __name__ == "__main__":
    unittest.main()
