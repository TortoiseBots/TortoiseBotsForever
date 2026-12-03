#!/usr/bin/env python3
"""Wiring test for guild sub-orders between bots (TBF #609).

Pinned here: a craft order that cannot source a reagent queues a child order on
a free guild bot; placement enforces the depth limit and the branch loop guard,
creates the child with its parent and root-giver links and arms it; the parent
takes a delivered child from the guild bank; a failed or cancelled child lands
on the parent's need list; cancelling a parent walks the branch and keeps a
child's carrying delivery; reassign recomputes the child's type. The pure queue
is compiled and run beside these source checks.

Run:
  python3 forever/tools/test_guild_order_sub_order_wiring.py
  python3 forever/tools/test_guild_order_sub_order_wiring.py --mutate   # must FAIL
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False
STORE = "forever/src/host/TbHostGuildOrders.cpp"
HEADER = "forever/src/host/TbHostGuildOrders.h"
QUEUES = "forever/src/host/TbHostGuildOrderQueues.cpp"
REASSIGN = "forever/src/host/TbHostGuildOrderReassign.cpp"
ADDON = "forever/src/host/TbAddonOrders.cpp"
QUEUE_HEADER = "runtime/GuildOrderSubOrderQueue.h"
CONFIG = "forever/conf/aiplayerbot.conf.dist"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def store_text():
    text = read(STORE)
    if MUTATE:
        # The failing case first: a placer that skips the depth gate would
        # chain components without a limit.
        text = text.replace("SubOrderDepthAllows", "BypassDepth")
    return text


def between(text, start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


class TestGuildOrderSubOrderWiring(unittest.TestCase):
    def test_public_seam(self):
        header = read(HEADER)
        for symbol in ("RequestSupply", "SubOrderDelivered", "NoteSubOrderFailed",
                       "BranchBots", "OrderDepth", "CoveredSubOrderItems",
                       "CollectableSubOrderItems", "UnfinishedSubOrderItems",
                       "SubOrderCandidateUsable", "TakeMissingReagentRequest",
                       "TickSubOrderPlacement"):
            self.assertIn(symbol, header, f"missing {symbol} in {HEADER}")

    def test_queue_and_placement_use_the_pure_rules(self):
        store = store_text()
        self.assertIn('#include "runtime/GuildOrderSubOrderQueue.h"', store)
        queue_header = read(QUEUE_HEADER)
        for symbol in ("SubOrderQueue", "TakeDue", "Retry", "FreshItems",
                       "SubOrderScanState", "SubOrderDrainOffset", "SubOrderRequestDue"):
            self.assertIn(symbol, queue_header, f"missing {symbol} in {QUEUE_HEADER}")
        for symbol in ("SubOrderDepthAllows", "SubOrderLoopFree", "PlanSubOrderScan",
                       "AdvanceSubOrderScan", "NoteSubOrderCandidate",
                       "ClassifySubOrderScan", "SubOrderRecheckPasses",
                       "kSubOrderPlannerEvalsPerTick"):
            self.assertIn(symbol, store, f"missing {symbol} in {STORE}")
        self.assertIn("TickSubOrderPlacement", read("forever/src/TbBotMgr.cpp"))
        # The roster scan is world work gated in the store, never per bot pass.
        self.assertIn("nextSubOrderScanMs", store)
        self.assertIn("kSubOrderSliceRetryMs", store)
        # A component supplied by a child, a request or the player is skipped
        # so the ladder keeps working the rest.
        self.assertIn("UnfinishedSubOrderItems", store)
        self.assertIn("r.blocked =", store)
        self.assertIn("bool blocked = false;", read("forever/src/host/TbHostCraftOrderPure.h"))
        self.assertIn("if (r.blocked)", read("forever/src/host/TbHostCraftOrderPure.h"))

    def test_child_row_links_to_its_parent(self):
        store = store_text()
        block = between(store, "OrderRecord child;", "SetOrderWorking(child.botGuidLow, true);")
        self.assertIn("child.botGuidLow = best.guid;", block)
        self.assertIn("child.giverGuidLow = parent.botGuidLow;", block)
        self.assertIn("child.parentBotGuidLow = parent.botGuidLow;", block)
        self.assertIn("child.rootGiverGuidLow = parent.rootGiverGuidLow ? parent.rootGiverGuidLow : parent.giverGuidLow;", block)
        self.assertIn("child.type = best.canMake ? OrderType::Craft : OrderType::Farm;", block)
        self.assertIn("child.itemId = request.itemId;", block)
        self.assertIn("child.amount = request.count;", block)
        self.assertIn("GiveOrder(child)", block)
        # Only a free guild bot (never the parent, a player or a hire) is asked.
        self.assertIn("guild_order_access::TakesGuildOrders(guidLow)", store)
        self.assertIn("guidLow != parentBotGuidLow", store)
        self.assertIn("bot->GetGuildId() != parent.guildId", store)

    def test_craft_leg_queues_only_what_it_could_not_source(self):
        store = store_text()
        self.assertIn("TryDelegateCraftReagent", store)
        block = between(store, "bool TryDelegateCraftReagent(", "// A child that ended")
        self.assertIn('TakeMissingReagentRequest(botGuidLow, itemId, count)', block)
        self.assertIn("NeedListHas(rec.needItems, itemId)", block)
        self.assertIn("CoveredSubOrderItems(botGuidLow)", block)
        self.assertIn("RequestSupply(botGuidLow, itemId, count)", block)
        self.assertIn("SupplyStep::Sub", block)
        self.assertIn('res == "missing-reagents"', store)
        # The host provider hands the failed reagent to the tick.
        self.assertIn("_missingReagent[botGuidLow] = { rdec.reagentItemId, rdec.missingCount };", store)
        self.assertIn("TakeMissingReagentRequest", store)
        # A delivered child stops covering the item once the parent took it
        # from the guild bank.
        self.assertIn("SubOrderDelivered(botGuidLow, rdec.reagentItemId);", store)

    def test_branch_failure_lands_on_the_parent_need_list(self):
        store = store_text()
        block = between(store, "void NoteSubOrderFailed(", "std::vector<uint32_t> BranchBots(")
        self.assertIn("MergeNeedItem(row.needItems, itemId, count)", block)
        self.assertIn("KeepLegOnNeedClear", block)
        self.assertIn("SupplyStep::Sub", store)
        self.assertIn("OrderState::Waiting", block)
        self.assertIn("OrderReason::NeedItems", block)
        # A child ending without a hand-off reports its missing amount.
        end = between(store, "void NoteSubOrderEnded(", "} // namespace")
        self.assertIn("HandOffSucceeded(rec.state)", end)
        self.assertIn("NoteSubOrderFailed(rec.parentBotGuidLow", end)
        self.assertGreaterEqual(store.count("NoteSubOrderEnded(rec);"), 4)

    def test_cancel_walks_the_branch_and_keeps_a_carrying_delivery(self):
        store = store_text()
        block = between(store, "bool CancelOrder(uint32_t botGuidLow, bool* outDeliveryKept)",
            "void ReserveGuildGoldForPurchase")
        self.assertIn("BranchRowsLocked", block)
        self.assertIn("for (OrderRecord const& row : branch)", block)
        self.assertIn("Clear(row.botGuidLow)", block)
        self.assertIn("CancelledChildDeposits", store)
        self.assertIn("DetachForFinalDelivery", store)
        self.assertIn("row.parentBotGuidLow = 0;", store)
        self.assertIn('outAction = "delivering";', store)
        self.assertIn("NoteSubOrderFailed(target->parentBotGuidLow", block)
        # A detached delivery runs without the work flag (also after restart).
        self.assertIn("row->state != OrderState::Delivering", store)
        # The caller learns the row detached, so it can say the stock still
        # arrives instead of reporting a plain removal.
        self.assertIn("*outDeliveryKept = deliveryKept;", block)
        self.assertIn('bool const deliveryKept = action == "delivering";', block)

    def test_reassign_recomputes_a_child_type(self):
        reassign = read(REASSIGN)
        block = between(reassign, "OrderRecord moved = original;", "moved.guildGoldHeld = 0;")
        self.assertIn("if (original.parentBotGuidLow && target)", block)
        self.assertIn("FindCraftRecipeForItem(target, original.itemId)", block)
        self.assertIn("OrderType::Craft : OrderType::Farm", block)
        self.assertIn('#include "host/TbHostProfession.h"', reassign)

    def test_rows_carry_parent_and_depth(self):
        store = store_text()
        self.assertIn('N("parent", o.parentBotGuidLow)', store)
        self.assertIn('.N("depth", tbhost::guild_orders::OrderDepth(o.botGuidLow))', store)
        self.assertIn('N("parent", ord->parentBotGuidLow)', store)
        # A guild's rows are listed top-first by branch so the window indents.
        block = between(store, "std::vector<OrderRecord> ListOrdersForGuild(", "namespace\n{")
        self.assertIn("rootAndDepth", block)
        self.assertIn("stable_sort", block)
        # The addon line has carried the parent field since #155; child rows
        # now populate it and arrive in branch order.
        self.assertIn("view.parent = order.parentBotGuidLow", read(ADDON))

    def test_config_gate_and_shipped_default(self):
        self.assertIn("sPlayerbotAIConfig.guildOrderSubOrders", read(STORE))
        self.assertIn("sPlayerbotAIConfig.guildOrderSubOrderDepth", read(STORE))
        conf = read(CONFIG)
        self.assertIn("AiPlayerbot.GuildOrderSubOrders = 1", conf)
        self.assertIn("AiPlayerbot.GuildOrderSubOrderDepth = 3", conf)

    def test_idle_candidate_is_judged_by_the_source_planner(self):
        # The sub-order scan probes a candidate that holds no order at all, so
        # the farm ability comes from the planner for the bot and item, never
        # from a running trip (which an idle candidate cannot have).
        store = store_text()
        ability = between(store, "static FarmAbility FarmAbilityFor(", "void ClearPending(")
        # The idle candidate asks the planner; the bot's own order keeps the
        # running-trip check (a bot told to stay must still refuse).
        self.assertIn("idleCandidate ? tbhost::guild_order_farm::CanFarmItem(bot, itemId)", ability)
        self.assertIn(": tbhost::guild_order_farm::HasFarmPlan(bot, itemId)", ability)
        self.assertIn("FarmAbilityFor(bot, itemId, true)", store)
        farm = read("forever/src/host/TbHostGuildOrderFarm.cpp")
        probe = between(farm, "bool CanFarmItem(Player* bot, uint32_t itemId)",
                        "bool HasFarmPlan(Player* bot, uint32_t itemId)")
        self.assertIn("PlanGuildOrderSources(bot, itemId, OrderType::Farm, false)", probe)
        # The probe obeys the leg's own-continent rule: a plan whose zones all
        # lie across the sea can never be walked, so a candidate there is not
        # promised the order.
        self.assertIn("DropCrossSeaFarmZones(plan.zones);", probe)
        self.assertIn("return !plan.zones.empty() && plan.zones.front().onBotMap;", probe)
        # No order row and no running trip: that is exactly what made every
        # idle candidate fail the old probe.
        self.assertNotIn("FindOrder", probe)
        self.assertNotIn("HasFarmPlan", probe)
        # The active leg keeps its stricter gate (Working farm row, drivable
        # engine, a zone on the bot's map or the login grace).
        active = between(farm, "bool HasFarmPlan(Player* bot, uint32_t itemId)",
                         "bool StepTravel(Player* bot")
        self.assertIn("OrderState::Working", active)
        self.assertIn("OrderType::Farm", active)
        self.assertIn("CanDriveFarmTrip", active)

    def test_craft_order_bot_starts_no_optional_fight(self):
        # A craft order's mail/cast/travel step only runs out of combat; a bot
        # in a camp that keeps pulling never lets the order tick run.
        self.assertIn("bool GuildOrderCraftWaiting(Player* bot);",
                      read("ai/playerbot/GuildOrderSources.h"))
        values = read("forever/src/slice/SliceGuildOrderValues.cpp")
        waiting = between(values, "bool GuildOrderCraftWaiting(Player* bot)", "} // namespace ai")
        self.assertIn("OrderState::Working", waiting)
        self.assertIn("OrderType::Craft", waiting)
        # The slice build compiles the slice values and the link stubs in one
        # target: each seam symbol has exactly one definition.
        self.assertNotIn("GuildOrderCraftWaiting", read("forever/src/slice/SliceLinkStubs.cpp"))
        grind = read("ai/playerbot/strategy/values/GrindTargetValue.cpp")
        pick = grind[grind.index("Unit* GrindTargetValue::FindTargetForGrinding"):]
        # Self-defence (the attackers loop) still answers; only the new-pull
        # pick stands down while the craft order waits.
        gate = "if (ai::GuildOrderCraftWaiting(bot) || ai::GuildOrderRecovering(bot))"
        self.assertLess(pick.index('logGrind(unit, "(hostile) selected.");'), pick.index(gate))
        self.assertLess(pick.index(gate),
                        pick.index('context->GetValue<std::list<ObjectGuid> >("possible targets")'))
        # The wider idle fallback is another way to start a fight.
        calc = grind[grind.index("Unit* GrindTargetValue::Calculate"):
                     grind.index("Unit* GrindTargetValue::FindTargetForGrinding")]
        self.assertIn("if (!target && !ai::GuildOrderCraftWaiting(bot) && !ai::GuildOrderRecovering(bot))", calc)

    def _compile_and_run(self, source, name, expect):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        with tempfile.TemporaryDirectory(prefix="guild-sub-order-") as tmp:
            exe = os.path.join(tmp, name)
            cmd = [
                gxx, "-std=c++20", "-O1", "-Wall", "-Wextra",
                "-I", ROOT,
                os.path.join(ROOT, "forever", "tools", source),
                "-o", exe,
            ]
            built = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([exe], capture_output=True, text=True, timeout=60)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn(expect, ran.stdout)

    def test_compiled_queue_behaviour(self):
        self._compile_and_run("test_guild_order_sub_order_queue.cpp",
            "test_guild_order_sub_order_queue", "OK:")

    def test_compiled_craft_blocked_component_behaviour(self):
        self._compile_and_run("test_craft_order.cpp", "test_craft_order", "PASS:")


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
