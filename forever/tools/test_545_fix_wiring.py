#!/usr/bin/env python3
"""Wiring pins for the three adversarial findings on the #545 run-leader controls.

The host transitions need a live server (a world thread, bot engines, a character database), so the rules are pinned in
the source; each assertion fails on the code before its fix.

  1 a skip cancels the skipped step's queued orders, tasks and pull before the next step is observed, and a skip is
    refused while the party is in a fight (a pull that is fighting is not cut under the bots)
  2 a given item's instance rows and its ledger row are deleted in ONE committed transaction, queued on the
    asynchronous connection (the core prepares the item deletes for that connection only; a direct commit asserts):
    the in-memory DestroyItem only marks ITEM_REMOVED for the next inventory save, so a crash before that save must
    still find the ledger row (the login cleanup is the same ordering)
  3 a hand-out (and a re-grant) reaches only bots on the run's authorized roster, and the same roster decides which
    existing grants are reclaimed
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src" / "host"


def text(rel):
    return (SRC / rel).read_text()


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class SkipCancelsQueuedWork(unittest.TestCase):
    def test_skip_refuses_a_fight_and_cancels_the_step_work(self):
        run = text("run/TbRun.cpp")
        body = function_body(run, r"SkipOutcome SkipRun\(RunRec& rec, uint32 nowMs, Player\* commander\)\s*\{")
        # A pull that is fighting stays: the skip waits for the fight to end (stop's own rule). A bare combat flag
        # (no victim, nobody attacking) is no fight and does not refuse it: a pet alone in one is the #806 case, and
        # the run's own counted fight (a boss or event phase) still refuses it.
        self.assertIn("PartyFighting(rec)", body)
        self.assertLess(body.index("PartyFighting(rec)"), body.index("DungeonRun::Skip(rec.run)"))
        # The skipped step's queued orders, pending results, open/loot tasks and pull die before Observe reads the next step.
        self.assertIn("CancelRunWork(rec, true)", body)
        self.assertLess(body.index("CancelRunWork(rec, true)"), body.index("Observe(rec, nowMs, nullptr)"))


class CleanupIsOneTransaction(unittest.TestCase):
    def test_instance_rows_and_ledger_row_commit_together(self):
        give = text("run/TbRunGiveItems.cpp")
        drop = function_body(give, r"void DropGivenItem\(uint32 itemGuidLow\)\s*\{")
        self.assertIn("CharacterDatabase.BeginTransaction()", drop)
        self.assertIn("Item::DeleteFromDB(trans, itemGuidLow)", drop)
        self.assertIn("Item::DeleteFromInventoryDB(trans, itemGuidLow)", drop)
        self.assertIn("ai_run_given_item", drop)
        self.assertIn("CharacterDatabase.CommitTransaction(trans)", drop)
        self.assertNotIn("DirectCommitTransaction", drop)
        # the ledger statement and the instance delete are in the same transaction object
        self.assertLess(drop.index("BeginTransaction"), drop.index("Item::DeleteFromDB"))
        self.assertLess(drop.index("Item::DeleteFromDB"), drop.index("CommitTransaction"))

    def test_take_and_login_cleanup_use_the_transaction(self):
        give = text("run/TbRunGiveItems.cpp")
        take = function_body(give, r"void TakeGiven\(RunRec& rec, ObjectGuid bot\)\s*\{")
        self.assertIn("DropGivenItem(row.itemGuid)", take)
        self.assertNotIn("RunGivenRowDelete(row.itemGuid)", take)
        cleanup = function_body(give, r"void CleanupGivenOnLogin\(Player\* player\)\s*\{")
        self.assertIn("DropGivenItem(itemGuidLow)", cleanup)
        self.assertNotIn("RunGivenRowDelete(itemGuidLow)", cleanup)


class RosterBoundsEveryGrant(unittest.TestCase):
    def test_give_filters_by_roster(self):
        give = text("run/TbRunGiveItems.cpp")
        on_roster = function_body(give, r"bool OnRoster\(RunRec const& rec, ObjectGuid guid\)\s*\{")
        self.assertIn("guid == rec.leader", on_roster)
        self.assertIn("rec.bound.count(guid)", on_roster)
        body = function_body(give, r"void GiveNeeded\(RunRec& rec, Player\* lead, std::vector<RunItemNeed::GiveOrder> const& orders\)\s*\{")
        self.assertIn("OnRoster(rec, bot->GetGUID())", body)
        self.assertLess(body.index("OnRoster(rec, bot->GetGUID())"), body.index("Item::CreateItem("))
        # ownership is still read right before the grant
        self.assertLess(body.index("HasItemCount(order.item"), body.index("Item::CreateItem("))

    def test_reclaim_uses_the_roster(self):
        give = text("run/TbRunGiveItems.cpp")
        body = function_body(give, r"bool TickGiven\(RunRec& rec, Player\* lead, bool realPlayer\)\s*\{")
        self.assertIn("in.groupBots.push_back(rec.leader.GetCounter())", body)
        self.assertIn("rec.bound", body)
        self.assertNotIn("group->GetMemberSlots()", body)

    def test_player_led_start_fills_the_roster_before_it_gives(self):
        run = text("run/TbRun.cpp")
        body = function_body(run, r"StartOutcome StartPlayerLedRun\([^)]*\)\s*\{")
        self.assertLess(body.index("rec->bound[bot->GetGUID()] = entry;"), body.index("GiveNeeded(*rec, tank, needs.give)"))


if __name__ == "__main__":
    unittest.main()
