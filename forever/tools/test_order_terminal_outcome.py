#!/usr/bin/env python3
"""Terminal outcomes for every sequence a queue-destruction path drops.

An accepted order ticket ends once: `queued`, then one terminal word (`ok` or `fail:<code>`). A bot's logout erased its whole order
queue, its pending interrupt and its multi-tick errand without publishing them, so the engine only ended those tickets as `lost`
after its 30 s timeout; the run's cancel dropped every queued sequence but published only the newest one. Both paths must publish a
terminal word for EVERY sequence they drop, through the same helper normal cancellation uses.

Run: python3 -m unittest forever/tools/test_order_terminal_outcome.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def text(rel):
    return (ROOT / rel).read_text()


ORDERS = text("forever/src/host/TbOrders.cpp")
API = text("forever/src/host/TbOrdersApi.h")
BOTMGR = text("forever/src/TbBotMgr.cpp")
PROF_H = text("forever/src/host/TbHostProfession.h")
PROF_CPP = text("forever/src/host/TbHostProfession.cpp")
RIDE_H = text("forever/src/host/TbHostTransport.h")
RIDE_CPP = text("forever/src/host/TbHostTransport.cpp")
TACTICS_H = text("forever/src/host/TbTactics.h")
TACTICS_CPP = text("forever/src/host/TbTactics.cpp")


def body_of(src, signature):
    at = src.index(signature)
    return src[at:src.index("\n}\n", at)]


class LogoutOutcomes(unittest.TestCase):
    def test_logout_publishes_every_queued_sequence(self):
        body = body_of(ORDERS, "void ForgetBotRecords(")
        erase = body.index("Recs().erase(")
        loop = body.index("for (Order const& order : rec->second.queue)")
        push = body.index('PushOrderOutcome(guid, order.seq, order.verb, "fail:logged-out");')
        self.assertLess(loop, push)
        self.assertLess(push, erase, "the outcome must be published before the record is erased")

    def test_logout_publishes_the_pending_interrupt_and_errand(self):
        body = body_of(ORDERS, "void ForgetBotRecords(")
        erase = body.index("Recs().erase(")
        for token in ("tactics::PendingInterruptSeq(guid)",
                      "tbhost::prof::OrderErrandAtLogout(guid",
                      "tbhost::ride::OrderErrandAtLogout(guid"):
            self.assertIn(token, body)
            self.assertLess(body.index(token), erase, f"{token} is read after the record is gone")
        # A dropped interrupt/errand is also released, not left ticking for a guid that left the world.
        self.assertIn("tactics::CancelPendingInterrupt(bot)", body)
        self.assertIn("tbhost::prof::CancelOrderErrand(bot)", body)
        self.assertIn("tbhost::ride::CancelOrderErrand(bot)", body)
        # One terminal word per sequence: the errand's own finished word if it has one, else the logout.
        self.assertIn('errandResult.empty() ? "fail:logged-out" : errandResult', body)

    def test_logout_reads_the_errands_before_their_state_is_cleared(self):
        call = BOTMGR.index("h3::ForgetBotRecords(")
        cleared = BOTMGR.index("tbhost::prof::ClearBotErrands(")
        self.assertLess(call, cleared, "the errand sequence must be read while the errand still exists")

    def test_forget_takes_the_bot_so_it_can_read_the_errands(self):
        self.assertIn("void ForgetBotRecords(Player* bot);", API)
        self.assertIn("void ForgetBotRecords(Player* bot)", ORDERS)
        self.assertIn("h3::ForgetBotRecords(", BOTMGR)

    def test_run_cancel_publishes_every_removed_sequence(self):
        body = body_of(ORDERS, "uint32 CancelRunOrders(")
        self.assertIn("CancelFromRun(", body)
        self.assertIn('PushOrderOutcome(bot, order.seq, order.verb, "fail:cancelled");', body)
        # Inside the cancel's callback: one word per removed order, not only the newest sequence.
        self.assertLess(body.index("CancelFromRun("), body.index('PushOrderOutcome(bot, order.seq'))
        self.assertLess(body.index('PushOrderOutcome(bot, order.seq'), body.index("return uint32(removed);"))

    def test_no_other_path_destroys_a_queue(self):
        # The two destruction sites are the logout erase and the run's cancel; a third would need its own terminal word.
        self.assertEqual(ORDERS.count("queue.clear("), 0)
        self.assertEqual(ORDERS.count("queue.erase("), 0)
        self.assertEqual(ORDERS.count("Recs().erase("), 1)
        self.assertEqual(ORDERS.count("CancelFromRun("), 1)

    def test_errand_accessor_reads_the_sequence_and_the_finished_word(self):
        for h, cpp, ns in ((PROF_H, PROF_CPP, "prof"), (RIDE_H, RIDE_CPP, "ride")):
            self.assertIn("bool OrderErrandAtLogout(ObjectGuid const& bot", h)
            body = body_of(cpp, "bool OrderErrandAtLogout(ObjectGuid const& bot")
            self.assertIn("orderSeq = 0;", body)
            self.assertIn("result.clear();", body)
        prof = body_of(PROF_CPP, "bool OrderErrandAtLogout(ObjectGuid const& bot")
        self.assertIn("gather.active", prof)
        self.assertIn("craft.active", prof)
        self.assertIn("outcome.result", prof)
        ride = body_of(RIDE_CPP, "bool OrderErrandAtLogout(ObjectGuid const& bot")
        self.assertIn("orderSeq", ride)
        self.assertIn("active", ride)

    def test_interrupt_sequence_and_cancel_are_addressable_by_guid(self):
        for sig in ("uint32 CancelPendingInterrupt(ObjectGuid const& bot);",
                    "uint32 PendingInterruptSeq(ObjectGuid const& bot);"):
            self.assertIn(sig, TACTICS_H)
        self.assertIn("uint32 CancelPendingInterrupt(ObjectGuid const& bot)", TACTICS_CPP)
        self.assertIn("uint32 PendingInterruptSeq(ObjectGuid const& bot)", TACTICS_CPP)


if __name__ == "__main__":
    unittest.main()
