"""The commanded pull's held-party join delay comes from configuration.

A `pull` order's party hold must use `AiPlayerbot.PullDpsJoinDelay` and a
`pullback`'s `AiPlayerbot.PullBackDpsJoinDelay`; the 3-second constant both
verbs once shared is gone, and an order's own `[seconds]` still wins (the pure
rule is exercised by tools/test_pull_join_delay.cpp). Pins the module side: the
order host resolves the delay through that rule with the configured values,
the shipped template carries the documented defaults, and the config key list
no longer calls the forward delay dead.

Run: python3 -m unittest tools/test_pull_join_delay_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
ORDERS = ROOT / "forever/src/host/TbOrders.cpp"
PURE = ROOT / "forever/src/host/TbPullJoinPure.h"


class PullJoinDelayWiringTest(unittest.TestCase):
    def setUp(self):
        self.orders = ORDERS.read_text()

    def test_the_order_host_resolves_both_verbs_through_the_rule(self):
        self.assertIn("uint32 const delay = PullJoinDelay(false, option);", self.orders)
        self.assertIn("uint32 const delay = PullJoinDelay(true, option);", self.orders)

    def test_the_rule_is_fed_the_configured_delays(self):
        body = PURE.read_text()
        self.assertIn("if (option.hasSeconds)", body)
        self.assertIn("return option.seconds;", body)
        self.assertIn("return pullback ? defaults.pullback : defaults.pull;", body)
        start = self.orders.index("uint32 PullJoinDelay(bool pullback")
        helper = self.orders[start:self.orders.index("\n}\n", start)]
        self.assertIn("sPlayerbotAIConfig.pullDpsJoinDelay", helper)
        self.assertIn("sPlayerbotAIConfig.pullBackDpsJoinDelay", helper)

    def test_no_hardcoded_join_delay_is_left(self):
        self.assertNotIn("kPullJoinDelaySeconds", self.orders)
        # Both verbs place the hold with the resolved delay, not a constant.
        self.assertEqual(self.orders.count("PausePartyPullHold(bot, delay"), 2)

    def test_the_shipped_template_sets_the_documented_defaults(self):
        shipped = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
        self.assertIn("AiPlayerbot.PullDpsJoinDelay = 10", shipped)
        self.assertIn("AiPlayerbot.PullBackDpsJoinDelay = 5", shipped)
        loader = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
        self.assertIn('config.GetIntDefault("AiPlayerbot.PullDpsJoinDelay", 10)', loader)

    def test_the_config_key_list_marks_the_forward_delay_wired(self):
        keys = (ROOT / "docs/server/config-keys.md").read_text()
        row = next(line for line in keys.splitlines()
                   if line.startswith("| `AiPlayerbot.PullDpsJoinDelay` |"))
        columns = [cell.strip() for cell in row.strip("|").split("|")]
        self.assertEqual(columns[3], "yes")
        self.assertIn("forever/src/host/TbOrders.cpp", columns[4])


if __name__ == "__main__":
    unittest.main()
