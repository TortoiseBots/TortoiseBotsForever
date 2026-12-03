#!/usr/bin/env python3
"""Wiring test for W7 (professions: the ordered half, plus the node sweep every bot's kit carries).
Run:
  python3 -m unittest forever/tools/test_w7_prof_wiring.py
  python3 forever/tools/test_w7_prof_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class TestW7ProfWiring(unittest.TestCase):
    def test_gather_policy_checks_lock_skill(self):
        policy = read("ai/playerbot/policy/profession/GatherNodePolicy.h")
        if MUTATE:
            policy = policy.replace("f.botSkill < f.reqSkill", "false")
        self.assertIn("f.botSkill < f.reqSkill", policy, "GatherNodePolicy must check lock skill vs bot skill")
        self.assertIn('"skill"', policy)

    def test_host_profession_uses_policies_and_core_handlers(self):
        host = read("forever/src/host/TbHostProfession.cpp")
        self.assertIn("EvaluateGatherNode", host)
        self.assertIn("StepGatherErrand", host)
        self.assertIn("EvaluateCraftForSelf", host)
        self.assertIn("StepCraftErrand", host)
        self.assertIn("HandleCastSpellOpcode", host)
        self.assertIn("SendGameObjectUse(", host)
        self.assertIn("HandleAutostoreLootItemOpcode", host)
        self.assertIn("TeachTrainerSpell", host)
        self.assertNotIn("SetSkill", host)
        self.assertNotIn("WorldDatabase.Query", host)
        self.assertNotIn("WorldDatabase.PQuery", host)

    def test_orders_and_state_wired(self):
        orders = read("forever/src/host/TbOrders.cpp")
        for verb in ('"learn-prof"', '"gather"', '"craft"'):
            self.assertIn(verb, orders, f"missing verb {verb} in TbOrders.cpp")
        if MUTATE:
            orders = orders.replace("PollOrderErrand", "DisabledPoll")
        self.assertIn("PollOrderErrand", orders, "TbOrders must poll multi-tick gather/craft errands")
        mgr = read("forever/src/TbBotMgr.cpp")
        self.assertIn("tbhost::prof::TickErrands", mgr, "TbBotMgr must tick gather/craft errands")
        state = read("forever/src/host/TbPartyState.cpp")
        self.assertIn('"prof"', state)

    def test_gather_sweep_on_by_default(self):
        # TBF #608: the node sweep is every bot's, on by default (TortoiseBots parity). The switch gates the
        # action, the free kit carries the strategy, and the factory gives it to a commanded bot too.
        conf = read("forever/conf/tortoisebots.conf.dist")
        self.assertIn("TortoiseBots.World.Professions = 1", conf)
        mgr = read("forever/src/TbBotMgr.cpp")
        self.assertIn('"TortoiseBots.World.Professions"', mgr)
        add_loot = read("ai/playerbot/strategy/actions/AddLootAction.cpp")
        self.assertIn("ProfessionsEnabled()", add_loot)
        self.assertIn("DecideGatherLoot(facts)", add_loot)
        self.assertIn('"gather", "roll"', read("ai/playerbot/policy/world/FreeKitPolicy.h"))
        self.assertIn('addStrategy("gather")', read("forever/src/slice/SliceAiFactory.cpp"))

    def test_gather_danger_is_a_real_threat_and_refusals_retry(self):
        policy = read("ai/playerbot/policy/profession/GatherNodePolicy.h")
        self.assertIn("IsGatherThreat", policy, "the policy must judge a real threat, not any fight nearby")
        self.assertIn('"pending:combat"', policy, "an errand keeps its node while the bot fights")
        host = read("forever/src/host/TbHostProfession.cpp")
        if MUTATE:
            host = host.replace("IsGatherThreat(facts)", "true")
        self.assertIn("IsGatherThreat(facts)", host, "gather danger must use the threat policy")
        self.assertIn("c->CanStartAttack(bot, false)", host, "a mob that would aggro the bot is the danger")
        if MUTATE:
            host = host.replace("refusal.spellId == spellId", "true")
        self.assertIn("refusal.spellId == spellId", host,
                      "only the gather spell's own refusal belongs to the node")
        self.assertIn("kGatherCastRetryMs", host, "a refused gather cast must be retried")
        self.assertIn('return "cast-refused"', host)
        orders = read("forever/src/host/TbHostGuildOrders.cpp")
        if MUTATE:
            orders = orders.replace('outReason = "fighting";', "")
        self.assertIn('outReason = "fighting";', orders,
                      "the farm leg must wait out a fight instead of walking off")

    def test_craft_errand_parks_bot_and_pauses_engine(self):
        # A cast begun while the bot is walking is refused by the core, and the
        # errand then reads as craft-no-item; the free kit's wandering also walks
        # the bot off mid-cast. Every craft cast starts from a standstill, and the
        # engine is off while a gather/craft errand owns the bot's feet.
        host = read("forever/src/host/TbHostProfession.cpp")
        if MUTATE:
            host = host.replace("bot->StopMoving();", "")
        self.assertIn("bot->StopMoving();", host,
                      "the craft errand must stop the bot before it casts")
        self.assertIn("MoveIdle();", host,
                      "the craft errand must drop the generator that would walk it off again")
        mgr = read("forever/src/TbBotMgr.cpp")
        if MUTATE:
            mgr = mgr.replace("tbhost::prof::HasActiveErrand(me)", "false")
        self.assertIn("tbhost::prof::HasActiveErrand(me)", mgr,
                      "TbBotMgr must pause the engine while a gather/craft errand runs")


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
