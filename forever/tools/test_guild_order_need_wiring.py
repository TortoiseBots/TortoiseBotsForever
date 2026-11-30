#!/usr/bin/env python3
"""Wiring pins for the guild order need list (TBF #610).

The core cannot run here, so these pin the pieces the live host uses: the
pure update rule, the craft policy that skips a blocked material instead of
stopping the other reagents, the provider report, the tick that parks/resumes
the row, and the once-per-change whisper. The store contract is the host row,
so the obsolete legacy declarations must be gone.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "forever" / "src" / "host"
POLICY = ROOT / "runtime" / "GuildOrderNeedPolicy.h"
LEGACY_STORE = ROOT / "runtime" / "GuildOrderStore.h"


def read(path):
    return Path(path).read_text(encoding="utf-8")


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


class NeedWiring(unittest.TestCase):
    def setUp(self):
        self.policy = read(POLICY)
        self.craft = read(HOST / "TbHostCraftOrderPure.h")
        self.impl = read(HOST / "TbHostGuildOrders.cpp")
        self.impl_clean = strip_comments(self.impl)
        self.hdr = read(HOST / "TbHostGuildOrders.h")
        self.catalog = read(HOST / "TbTextCatalog.h")

    def test_update_rule_prunes_merges_and_parks(self):
        self.assertIn("struct NeedListUpdate", self.policy)
        body = self.policy[self.policy.index("inline NeedListUpdate UpdateNeedList("):]
        self.assertIn("PruneNeedItems(out.items, blockedNow);", body)
        self.assertIn("MergeNeedItem(out.items, item.itemId, item.count);", body)
        self.assertIn("out.park = !sourceableLeft && !out.items.empty();", body)

    def test_craft_policy_skips_a_blocked_material(self):
        self.assertIn("uint32_t outputCount = 1", self.craft)
        self.assertIn("std::vector<TortoiseBots::GuildOrders::NeedItem> blocked;", self.craft)
        self.assertIn("decision.blocked.push_back({ r.itemId, count });", self.craft)
        # The blocked count is the whole order's shortfall, not one craft's.
        self.assertIn("uint64_t const totalNeed = uint64_t(r.needPerCraft) * crafts;", self.craft)

    def test_provider_fills_the_report(self):
        self.assertIn("CraftSupplyReport& outSupply", self.hdr)
        for pin in (
            "DecideCraftReagentStep(reqs, wantCount);",
            "outSupply.evaluated = true;",
            "outSupply.blocked = rdec.blocked;",
            "outSupply.sourceableLeft = rdec.action != tbhost::craft_order::CraftReagentAction::MissingReagents;",
            'outReason = "need-items";',
        ):
            self.assertIn(pin, self.impl_clean, pin)
        self.assertNotIn('"missing-reagents"', self.impl_clean)

    def test_tick_applies_the_report(self):
        self.assertIn("CraftSupplyReport supplyReport;", self.impl_clean)
        self.assertIn("budget.capped, budget.remainingCopper, supplyReport);", self.impl_clean)
        self.assertIn("ApplyCraftSupplyReport(rec, supplyReport, bot);", self.impl_clean)
        self.assertIn("if (ok || needDirty)", self.impl_clean)
        self.assertIn('res == "need-items"', self.impl_clean)

    def test_park_and_resume(self):
        self.assertIn("NeedListUpdate const update = UpdateNeedList(record.needItems, supply.blocked, supply.sourceableLeft);",
            self.impl_clean)
        self.assertIn("OrderState const wantedState = update.park ? OrderState::Waiting : OrderState::Working;",
            self.impl_clean)
        self.assertIn("OrderReason const wantedReason = update.park ? OrderReason::NeedItems : OrderReason::None;",
            self.impl_clean)
        self.assertIn("record.supplyStep = SupplyStep::Need;", self.impl_clean)
        self.assertIn("record.supplyStep = SupplyStep::None;", self.impl_clean)
        self.assertIn("ClearNeedList(rec);", self.impl_clean)

    def test_parked_row_uses_the_slow_lane(self):
        for pin in (
            "bool const parkedNeed = rec.type == OrderType::Craft && rec.state == OrderState::Waiting &&",
            "rec.reason == OrderReason::NeedItems && !rec.needItems.empty();",
            "NeedLaneShouldRun(botGuidLow, bot, rec, uint32_t(nowMs))",
            "NoteNeedLaneCheck(botGuidLow, bot, rec, uint32_t(nowMs));",
            "ClearNeedLane(botGuidLow);",
            "NeedLadderCheckDue(nowMs, lane.lastCheckMs)",
            "NeedHaveNow(bot, record.itemId) > lane.targetHave",
            "NeedHaveNow(bot, item.itemId) > NeedHaveAtCheck(lane, item.itemId)",
            "s.needLanes.erase(botGuidLow);",
        ):
            self.assertIn(pin, self.impl_clean, pin)

    def test_whisper_once_per_change(self):
        self.assertIn("struct NeedWhisperStep", self.policy)
        self.assertIn("out.told = NeedListTold(lastToken, now);", self.policy)
        for pin in (
            "NeedWhisperStep const plan = PlanNeedWhisper(record.lastNeedWhisper, record.needItems,",
            "record.needWhispered = plan.told;",
            "NeedWhisperTokenUnion(record.lastNeedWhisper, record.needItems)",
            'tbtext::Whisper(bot, giver, "tb_order_need_items"',
        ):
            self.assertIn(pin, self.impl_clean, pin)
        # The stored flag is not the decision: a row written while the list was
        # empty must still tell a list another leg added.
        self.assertNotIn("NeedWhisperDue(record.state, record.reason, !record.needItems.empty(), record.needWhispered)",
            self.impl_clean)

    def test_row_level_sync_tells_a_foreign_need_list(self):
        # A failed child order writes the parent's need list; the tick has to
        # tell it even when no craft report is evaluated this round.
        self.assertIn(
            "if (rec.type == OrderType::Craft && !rec.needItems.empty() && SyncNeedWhisper(rec, bot))",
            self.impl_clean)
        tick = self.impl_clean[self.impl_clean.index("void TickBotOrder(Player* bot)"):]
        self.assertIn("GiveOrder(rec);", tick)
        self.assertIn("dirty |= SyncNeedWhisper(record, bot);", self.impl_clean)
        # The row-level sync runs before the parked-row early return.
        parked = tick.index("bool const parkedNeed")
        self.assertLess(tick.index("SyncNeedWhisper(rec, bot)"), parked)

    def test_whisper_text_exists(self):
        self.assertIn('{ "tb_order_need_items",', self.catalog)
        self.assertIn("To make {1} I still need {2}.", self.catalog)

    def test_legacy_store_declarations_are_gone(self):
        legacy = read(LEGACY_STORE)
        self.assertNotIn("AddNeedItem", legacy)
        self.assertNotIn("SetNeedItems", legacy)
        self.assertNotIn("ReplaceNeedItems", legacy)


if __name__ == "__main__":
    unittest.main()
