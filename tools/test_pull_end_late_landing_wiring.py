"""The pull end counts an instant opener's landing for the held party (#900).

An instant opener (a paladin's Judgement) lands at the cast and the tank's own
fight takes the next tick, so the pull's shot poll never sees the landing. The
pure rule is exercised by tools/test_pull_join_window_policy.cpp; this pins the
glue: PullEndAction calls it for a landed ordinary pull only (a pullback keeps
RestampPullParty), the helper needs the mob on the tank and counts only bots
the pull holds, and the bot side applies the rule to its own window.

Run: python3 -m unittest tools/test_pull_end_late_landing_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
PULL = (ROOT / "ai/playerbot/strategy/actions/PullActions.cpp").read_text()
AI = (ROOT / "ai/playerbot/PlayerbotAI.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class PullEndLateLandingWiringTest(unittest.TestCase):
    def test_pull_end_lands_only_an_ordinary_landed_pull(self):
        fn = body(PULL, "bool PullEndAction::Execute", "\n}\n")
        self.assertIn("if (landed && wasCommand && wasPullback)", fn)
        self.assertIn("else if (landed && !wasPullback)\n            LandPullPartyLate(bot, pullTarget, strategy);", fn)
        # before the pull's bookkeeping is dropped: the cast time is still known
        self.assertLess(fn.index("LandPullPartyLate("), fn.index("strategy->OnPullEnded();"))

    def test_helper_needs_the_mob_on_the_tank_and_skips_non_bots(self):
        fn = body(PULL, "void LandPullPartyLate(", "\n}\n")
        self.assertIn("target->GetVictim() == tank || target->GetThreatManager().GetThreat(tank) > 0.0f", fn)
        self.assertIn("if (!facts.mobOnTank)\n        return;", fn)
        self.assertIn("IsBot(member->GetGUID())", fn)
        self.assertIn("GetPullActionCastAgeMs()", fn)

    def test_bot_side_applies_the_rule_to_its_own_window(self):
        fn = body(AI, "bool PlayerbotAI::LandPullWindowLate(", "\n}\n")
        self.assertIn("ai::PullEndLandsWindow(pullWindow_, seconds, facts)", fn)
        self.assertIn('"wait for attack time")', fn)
        self.assertIn('"combat start time")->Set(pullWindow_.start)', fn)


if __name__ == "__main__":
    unittest.main()
