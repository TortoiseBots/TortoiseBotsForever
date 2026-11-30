"""Wiring pins for the pool money top-up on ForeverCore (TBF #636).

The legacy action (PoolMoneyTopUpAction.cpp) is in the slice build list and the slice registry, and every core-specific
question goes through the host helper header: the pool identity, the hired ledger, the once-per-level marker and the
class-trainer price. The Forever side must answer with the host's pool flag and class-row scan, the level marker must stay
in memory, and the action must ride the same `equipment audit` row as the pool gear top-up.

Run:
  python3 -m unittest forever/tools/test_pool_money_topup_wiring.py
  python3 forever/tools/test_pool_money_topup_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ACTION = (ROOT / "ai/playerbot/strategy/actions/PoolMoneyTopUpAction.cpp").read_text()
ACTION_H = (ROOT / "ai/playerbot/strategy/actions/PoolMoneyTopUpAction.h").read_text()
POLICY = (ROOT / "runtime/PoolMoneyTopUpPolicy.h").read_text()
HOST_H = (ROOT / "forever/src/host/TbPoolMoneyHost.h").read_text()
HOST = (ROOT / "forever/src/host/TbHostPoolMoney.cpp").read_text()
TRAVEL_H = (ROOT / "forever/src/host/TbHostTravelPurposes.h").read_text()
TRAVEL = (ROOT / "forever/src/host/TbHostTravelPurposes.cpp").read_text()
MAINTENANCE = (ROOT / "ai/playerbot/strategy/generic/MaintenanceStrategy.cpp").read_text()
GEN = (ROOT / "forever/tools/slice_gen_context.py").read_text()
SLICE_CTX = (ROOT / "forever/src/slice/SliceAiObjectContext.cpp").read_text()
SLICE = (ROOT / "forever/SLICE-W4.txt").read_text()
CONF = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
KEYS_DOC = (ROOT / "docs/server/config-keys.md").read_text()


def check_host(host_src):
    for needle in (
        "BotMgr::Instance().IsPoolBot(",
        "HireLifecycle::Instance().IsHired(",
        "s_lastTopUpLevel[bot->GetGUID().GetCounter()]",
        "tbhost::travel::NextClassTrainerCost(bot)",
    ):
        if needle not in host_src:
            raise AssertionError("host/TbHostPoolMoney.cpp missing: %s" % needle)


def check_trainer_cost(travel_src):
    for needle in (
        "uint32_t NextClassTrainerCost(Player const* bot)",
        "ReadRow(bot, row, UINT32_MAX)",
        "counted.insert(spellId).second",
        "total += row.cost",
    ):
        if needle not in travel_src:
            raise AssertionError("NextClassTrainerCost missing: %s" % needle)


def check_action(action):
    for needle in (
        '#include "host/TbPoolMoneyHost.h"',
        "tbs_poolmoney::IsPoolBot(bot)",
        "tbs_poolmoney::IsHired(bot)",
        "tbs_poolmoney::LastLevel(bot)",
        "tbs_poolmoney::MarkLevel(bot, level)",
        "tbs_poolmoney::NextClassTrainerCost(bot)",
        "TortoiseBots::PoolMoneyTopUpEligible",
        "TortoiseBots::PoolMoneyTopUpDue",
        "TortoiseBots::PoolMoneyTopUpFloor",
        "TortoiseBots::PoolMoneyTopUpAmount",
        "ClaimLifecycle::Instance().IsClaimed(",
        "ai->HasCheat(BotCheatMask::gold)",
    ):
        if needle not in action:
            raise AssertionError("PoolMoneyTopUpAction.cpp missing: %s" % needle)
    if "sRandomBotFacade" in action:
        raise AssertionError("the action must ask the host, not the legacy facade")
    # One look per level: the marker is set before the purse is read, also when the purse already covers the need.
    if not action.index("tbs_poolmoney::MarkLevel") < action.index("bot->GetMoney()"):
        raise AssertionError("the level must be marked before the purse is read")


class PoolMoneyTopUpWiring(unittest.TestCase):
    def test_action_is_in_the_slice_and_registered(self):
        listed = [l.strip() for l in SLICE.splitlines() if l.strip() and not l.startswith("#")]
        self.assertIn("ai/playerbot/strategy/actions/PoolMoneyTopUpAction.cpp", listed)
        self.assertIn("pool money top up", GEN)
        self.assertIn('creators["pool money top up"]', SLICE_CTX)
        self.assertIn('#include "playerbot/strategy/actions/PoolMoneyTopUpAction.h"', SLICE_CTX)

    def test_action_uses_the_policy_and_the_host(self):
        check_action(ACTION)
        self.assertIn("virtual bool isUsefulWhenStunned() override { return true; }", ACTION_H)

    def test_host_and_trainer_price(self):
        check_host(HOST)
        self.assertIn("uint32 NextClassTrainerCost(Player* bot);", HOST_H)
        self.assertIn("uint32_t NextClassTrainerCost(Player const* bot);", TRAVEL_H)
        check_trainer_cost(TRAVEL)

    def test_rides_the_equipment_audit(self):
        row = MAINTENANCE.index('"equipment audit"')
        self.assertIn('new NextAction("pool money top up", 5.0f)', MAINTENANCE[row:])

    def test_knob_is_shipped_and_documented_as_wired(self):
        self.assertIn("AiPlayerbot.PoolMoneyTopUp = 0", CONF)
        self.assertIn("| `AiPlayerbot.PoolMoneyTopUp` | `0` | bool | yes | `ai/playerbot/strategy/actions/PoolMoneyTopUpAction.cpp` |", KEYS_DOC)

    def test_policy_caps_and_pays_only_up_to_the_floor(self):
        self.assertIn("kPoolMoneyTopUpCapPerLevel = 10000", POLICY)
        self.assertIn("std::uint64_t const cap = std::uint64_t(botLevel) * kPoolMoneyTopUpCapPerLevel;", POLICY)
        self.assertIn("return floor > money ? floor - static_cast<std::uint32_t>(money) : 0;", POLICY)
        self.assertIn("std::uint64_t money, std::uint32_t floor", POLICY)

    def test_mutation_fails(self):
        with self.assertRaises(AssertionError):
            check_action(ACTION.replace("tbs_poolmoney::LastLevel(bot)", "0"))
        with self.assertRaises(AssertionError):
            check_host(HOST.replace("BotMgr::Instance().IsPoolBot(", "IsPoolBotLegacy("))
        with self.assertRaises(AssertionError):
            check_trainer_cost(TRAVEL.replace("counted.insert(spellId).second", "true"))


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        check_host(HOST.replace("BotMgr::Instance().IsPoolBot(", "IsPoolBotLegacy("))
        sys.exit(0)
    unittest.main()
