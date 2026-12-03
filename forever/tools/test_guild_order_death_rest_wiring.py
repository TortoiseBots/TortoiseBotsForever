#!/usr/bin/env python3
"""Wiring: an order bot rests while it heals from a death and revives at its
body.

A death in the mob camp the bot farms ended in the same loop: the spirit healer
revived it with resurrection sickness, the order's farm leg waited the sickness
out (`recovering`) while free will walked the bot back into the same mobs, and
the next revive was again the healer. The farm leg's gate now reaches the AI:
no new pull from the grind or attack-anything pick (an attacker is still
answered), the bot eats/drinks, and a plan elsewhere is walked to while it
heals. An order bot also corpse-runs instead of taking the healer's sickness.

Run: python3 -m unittest forever/tools/test_guild_order_death_rest_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text()


class OrderDeathRestWiring(unittest.TestCase):
    def test_the_ai_asks_the_order_whether_the_bot_is_recovering(self):
        self.assertIn("bool GuildOrderRecovering(Player* bot);",
                      read("ai/playerbot/GuildOrderSources.h"))
        values = read("forever/src/slice/SliceGuildOrderValues.cpp")
        start = values.index("bool GuildOrderRecovering(Player* bot)")
        body = values[start:values.index("\n}\n", start)]
        self.assertIn("row->state != OrderState::Working", body)
        self.assertIn("SPELL_ID_PASSIVE_RESURRECTION_SICKNESS", body)
        self.assertIn("GetHealthPct() < 50.0f", body)
        # The same gate the farm leg waits out; dead bots are not "recovering".
        self.assertIn("!bot->IsAlive()", body)

    def test_no_new_pull_while_recovering_and_revenge_survives(self):
        attack = read("ai/playerbot/strategy/actions/ChooseTargetActions.cpp")
        start = attack.index("bool AttackAnythingAction::isUseful()")
        body = attack[start:attack.index("\n}\n", start)]
        revenge = body.index("if (isRevenge)")
        self.assertLess(revenge, body.index("ai::GuildOrderRecovering(bot)"))
        grind = read("ai/playerbot/strategy/values/GrindTargetValue.cpp")
        self.assertIn("ai::GuildOrderRecovering(bot)", grind)
        self.assertIn("if (!target && !ai::GuildOrderCraftWaiting(bot) && !ai::GuildOrderRecovering(bot))",
                      grind)

    def test_order_bot_corpse_runs_instead_of_taking_the_healer_sickness(self):
        dead = read("ai/playerbot/strategy/values/DeadValues.cpp")
        start = dead.index("bool ShouldSpiritHealerValue::Calculate()")
        body = dead[start:]
        self.assertIn("bool const orderBot = ai::GuildOrderKeepsBotActive(bot);", body)
        self.assertIn("if (!orderBot && (ai->HasAura(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS, bot) || durability < 10))",
                      body)
        self.assertIn("if (!orderBot && deathCount > DEATH_COUNT_BEFORE_REVIVING_AT_SPIRIT_HEALER", body)
        # The corpse-in-the-pack path still hands the ghost to the healer.
        self.assertIn("safeReviveNoSafePoint_", body)
        self.assertIn("deadTime > 20 * MINUTE", body)

    def test_recovering_bot_walks_to_the_plan_instead_of_idling_in_the_camp(self):
        orders = read("forever/src/host/TbHostGuildOrders.cpp")
        start = orders.index("bool StepFarmItem(")
        body = orders[start:orders.index("// No node in reach: walk to the planned farm zone", start)]
        gate = body.index("SPELL_ID_PASSIVE_RESURRECTION_SICKNESS")
        self.assertLess(gate, body.index("tbhost::guild_order_farm::StepTravel("))
        self.assertLess(body.index("BotFarmZoneId(bot) != row->farmZoneId"),
                        body.index("tbhost::guild_order_farm::StepTravel("))
        self.assertIn('outReason = "recovering"', body)
        self.assertIn("tbhost::guild_order_farm::ClearTrip(bot);", body)


if __name__ == "__main__":
    unittest.main()
