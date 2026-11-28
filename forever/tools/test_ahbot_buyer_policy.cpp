// Standalone policy test for the offline auction-house buyer's ForeverCore rules
// (forever/src/host/TbHostAhBotBuyerPure.h) and the TB verdict it acts on
// (runtime/policy/ah/AhBotServicePolicy.h).
// Build and run:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_ahbot_buyer_policy.cpp -o /tmp/test_ahbot_buyer_policy && /tmp/test_ahbot_buyer_policy

#include "../src/host/TbHostAhBotBuyerPure.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>
#include <vector>

namespace
{
int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

using namespace tbhost::ahbot;

BuyCandidateFacts APlayerListing()
{
    BuyCandidateFacts facts;
    facts.ownerKind = OwnerKind::Player;
    facts.ageSeconds = 3600;
    facts.buyoutOrUnitPrice = 1000;
    return facts;
}

bool Accepted(BuyCandidateFacts const& facts, bool includeBotListings = false)
{
    return IsBuyCandidate(facts, includeBotListings, 300);
}
} // namespace

int main()
{
    // A listing the seller itself owns (a seller character, or the seller account) is not a market offer: buying
    // it would move gold from nowhere to the seller.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.ownerIsSeller = true;
        CHECK(!Accepted(facts));

        facts = APlayerListing();
        facts.ownerIsSellerAccount = true;
        CHECK(!Accepted(facts));

        facts = APlayerListing();
        facts.ownerEmpty = true;
        CHECK(!Accepted(facts));

        // The plain player listing is the baseline every other case departs from.
        CHECK(Accepted(APlayerListing()));
    }

    // A listing a seller character already bid on is left alone.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.bidderIsSeller = true;
        CHECK(!Accepted(facts));
    }

    // Pool bots' listings are skipped by default (conjured-gold loop); IncludeBotListings restores TB parity.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.ownerKind = OwnerKind::Pool;
        CHECK(!Accepted(facts));
        CHECK(Accepted(facts, true));
    }

    // An owner whose account could not be verified is not a player: paying it could turn conjured buyer gold
    // back into pool gold, so it is skipped even with IncludeBotListings on.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.ownerKind = OwnerKind::Unknown;
        CHECK(!Accepted(facts));
        CHECK(!Accepted(facts, true));
        CHECK(!IsBidOnlyListing(facts, true, 300));

        // The default construction is Unknown, not Player: a caller that forgets to classify cannot buy.
        BuyCandidateFacts unclassified;
        unclassified.ageSeconds = 3600;
        unclassified.buyoutOrUnitPrice = 1000;
        CHECK(!Accepted(unclassified));
    }

    // A listing posted 10 s ago is too fresh to judge; the threshold itself is old enough.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.ageSeconds = 10;
        CHECK(!Accepted(facts));

        facts.ageSeconds = 299;
        CHECK(!Accepted(facts));

        facts.ageSeconds = 300;
        CHECK(Accepted(facts));
    }

    // Expired and buyout-less listings are never candidates.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.expired = true;
        CHECK(!Accepted(facts));

        facts = APlayerListing();
        facts.buyoutOrUnitPrice = 0;
        CHECK(!Accepted(facts));
    }

    // A listing with no buyout only takes a bid: never a candidate, but counted in skipped-bid.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.buyoutOrUnitPrice = 0;
        CHECK(!Accepted(facts));
        CHECK(IsBidOnlyListing(facts, false, 300));

        // The seller's own, a seller bid and a pool listing are not counted either.
        facts.ownerIsSeller = true;
        CHECK(!IsBidOnlyListing(facts, false, 300));

        facts = APlayerListing();
        facts.buyoutOrUnitPrice = 0;
        facts.ownerKind = OwnerKind::Pool;
        CHECK(!IsBidOnlyListing(facts, false, 300));
        CHECK(IsBidOnlyListing(facts, true, 300));

        facts = APlayerListing();
        facts.buyoutOrUnitPrice = 0;
        facts.ageSeconds = 10;
        CHECK(!IsBidOnlyListing(facts, false, 300));

        // A listing with a buyout is a candidate, not a skipped bid.
        CHECK(!IsBidOnlyListing(APlayerListing(), false, 300));
    }

    // A commodity costs unit price times every item; anything else costs its one price.
    {
        bool overflow = true;
        CHECK(BuyoutTotal(true, 25, 20, overflow) == 500);
        CHECK(!overflow);
        CHECK(BuyoutTotal(false, 500, 20, overflow) == 500);
        CHECK(!overflow);

        // A product that does not fit uint64 is refused, not wrapped.
        CHECK(BuyoutTotal(true, std::numeric_limits<std::uint64_t>::max(), 2, overflow) == 0);
        CHECK(overflow);
        CHECK(!BuyerAmountFits(0));

        // A price over the uint32 buyer rule is refused.
        CHECK(!BuyerAmountFits(kBuyerMaxCopper + 1));
        CHECK(BuyerAmountFits(kBuyerMaxCopper));
        CHECK(BuyerAmountFits(1));

        // A core value wider than the rule's uint32 is clamped to the cap, never wrapped to a lower price.
        CHECK(ClampBuyerCopper(500) == 500);
        CHECK(ClampBuyerCopper(kBuyerMaxCopper) == kBuyerMaxCopper);
        CHECK(ClampBuyerCopper(kBuyerMaxCopper + 1) == kBuyerMaxCopper);
        CHECK(ClampBuyerCopper(std::numeric_limits<std::uint64_t>::max()) == kBuyerMaxCopper);
    }

    // The TB rule answers Bid when there is no buyout (or when the bid stays under a buyout): round 1 must not
    // act on that. A buyout under the fair value is acted on.
    {
        ai::AhBotBuyEval const bid = ai::EvaluateAhBotBuyerCandidate(
            /*buyout*/ 0, /*currentBid*/ 0, /*startbid*/ 100, /*outbidIncrement*/ 5,
            /*fairPerUnit*/ 1000, /*stackCount*/ 1, /*vendorSellPrice*/ 0,
            /*alwaysBidMax*/ false, /*preventOverpay*/ true);
        CHECK(bid.action == ai::AhBotBuyDecision::Bid);
        CHECK(!ActOn(bid));

        ai::AhBotBuyEval const buyout = ai::EvaluateAhBotBuyerCandidate(
            500, 0, 100, 5, 1000, 1, 0, false, true);
        CHECK(buyout.action == ai::AhBotBuyDecision::Buyout);
        CHECK(ActOn(buyout));

        ai::AhBotBuyEval const tooExpensive = ai::EvaluateAhBotBuyerCandidate(
            5000, 0, 100, 5, 1000, 1, 0, false, true);
        CHECK(tooExpensive.action != ai::AhBotBuyDecision::Buyout);
        CHECK(!ActOn(tooExpensive));
    }

    // The vendor guard: an item the pool's vendor set holds is not bought above its vendor sell price.
    {
        ai::AhBotBuyEval const overVendor = ai::EvaluateAhBotBuyerCandidate(
            500, 0, 100, 5, 1000, 1, /*vendorSellPrice*/ 400, false, /*preventOverpay*/ true);
        CHECK(overVendor.action == ai::AhBotBuyDecision::Skip);
        CHECK(!ActOn(overVendor));

        ai::AhBotBuyEval const underVendor = ai::EvaluateAhBotBuyerCandidate(
            300, 0, 100, 5, 1000, 1, 400, false, true);
        CHECK(underVendor.action == ai::AhBotBuyDecision::Buyout);

        // With the guard off the same posting is bought.
        ai::AhBotBuyEval const guardOff = ai::EvaluateAhBotBuyerCandidate(
            500, 0, 100, 5, 1000, 1, 400, false, false);
        CHECK(guardOff.action == ai::AhBotBuyDecision::Buyout);
    }

    // The vendor guard compares the whole posting with what a vendor pays for the whole stack: the template's sell
    // price is per item. A 20-stack at 100 copper each is worth 2000, so a 1000-copper buyout is under it.
    {
        CHECK(VendorStackValue(100, 20) == 2000);
        CHECK(VendorStackValue(100, 1) == 100);
        CHECK(VendorStackValue(0, 20) == 0);
        CHECK(VendorStackValue(100, 0) == 0);
        CHECK(VendorStackValue(kBuyerMaxCopper, 2) == kBuyerMaxCopper);   // clamped, never wrapped

        std::uint32_t const stackValue = VendorStackValue(100, 20);
        ai::AhBotBuyEval const stackUnderVendor = ai::EvaluateAhBotBuyerCandidate(
            /*buyout*/ 1000, 0, 100, 5, /*fairPerUnit*/ 1000, /*stackCount*/ 20, stackValue, false, true);
        CHECK(stackUnderVendor.action == ai::AhBotBuyDecision::Buyout);

        // Above the stack's vendor value it is still refused: 2500 > 2000.
        ai::AhBotBuyEval const stackOverVendor = ai::EvaluateAhBotBuyerCandidate(
            2500, 0, 100, 5, 2000, 20, stackValue, false, true);
        CHECK(stackOverVendor.action == ai::AhBotBuyDecision::Skip);
        CHECK(!ActOn(stackOverVendor));
    }

    // The per-cycle candidate count comes from TB's "a-b" range.
    {
        CHECK(PickCount({ 1, 1 }, 0) == 1);
        CHECK(PickCount({ 3, 7 }, 0) == 3);
        CHECK(PickCount({ 3, 7 }, 4) == 7);
        CHECK(PickCount({ 3, 7 }, 5) == 3);
        CHECK(PickCount({ 5, 2 }, 9) == 5);   // ParseAhBotRange never yields this; the count still cannot exceed it
    }

    // A connected poster or bidder is left alone: the settlement's mail would reach their live mailbox before the
    // database has the sale, and a rolled-back settlement would then pay gold out of nowhere.
    {
        BuyCandidateFacts facts = APlayerListing();
        facts.ownerConnected = true;
        CHECK(!Accepted(facts));
        CHECK(!Accepted(facts, true));
        CHECK(!IsBidOnlyListing(facts, true, 300));

        facts = APlayerListing();
        facts.bidderConnected = true;
        CHECK(!Accepted(facts));
        CHECK(!Accepted(facts, true));
        CHECK(!IsBidOnlyListing(facts, true, 300));
    }

    // The scan cursor: a rotated start, one wrap so the ids before it are still examined, then a rebuild.
    {
        BuyScanCursor cursor;
        cursor.Begin(10, 0);
        CHECK(cursor.Index() == 0);
        for (std::size_t i = 0; i < 10; ++i)
        {
            CHECK(cursor.Index() == i);
            CHECK(!cursor.Complete());
            cursor.Step();
        }
        CHECK(cursor.Complete());
        CHECK(cursor.examined == 10);

        // The rotation is taken modulo the house size: 13 % 10 = 3, so the sweep starts at 3 and wraps to 0..2.
        cursor.Begin(10, 13);
        CHECK(cursor.Index() == 3);
        std::size_t const order[10] = { 3, 4, 5, 6, 7, 8, 9, 0, 1, 2 };
        for (std::size_t i = 0; i < 10; ++i)
        {
            CHECK(cursor.Index() == order[i]);
            CHECK(!cursor.Complete());
            cursor.Step();
        }
        CHECK(cursor.Complete());

        // An empty house is complete at once (the caller queues nothing and moves on).
        cursor.Begin(0, 5);
        CHECK(cursor.Complete());
        CHECK(cursor.examined == 0);
        cursor.Step();
        CHECK(cursor.examined == 0);

        // One id: the first step wraps back onto the start and completes the sweep.
        cursor.Begin(1, 0);
        CHECK(cursor.Index() == 0);
        CHECK(!cursor.Complete());
        cursor.Step();
        CHECK(cursor.Complete());
    }

    // The starvation regression: at the default target of one, an overpriced first listing fills the cycle's
    // candidates and the cursor stays on the listing after it, so the affordable second listing is examined by the
    // next cycle instead of waiting for the sweep to wrap (or never).
    {
        BuyScanCursor cursor;
        cursor.Begin(2, 0);
        std::vector<std::size_t> examined;
        std::size_t candidates = 0;
        std::size_t const target = 1;
        // Cycle one: examine the first listing, find a candidate, stop.
        while (!cursor.Complete() && candidates < target && cursor.examined < kBuyerScanCap)
        {
            examined.push_back(cursor.Index());
            cursor.Step();
            ++candidates;
        }
        CHECK(candidates == 1);
        CHECK(examined.size() == 1 && examined[0] == 0);
        // Cycle two starts where the first stopped: the second listing is reached, not skipped.
        cursor.examined = 0;
        candidates = 0;
        while (!cursor.Complete() && candidates < target && cursor.examined < kBuyerScanCap)
        {
            examined.push_back(cursor.Index());
            cursor.Step();
            ++candidates;
        }
        CHECK(examined.size() == 2 && examined[1] == 1);
        CHECK(cursor.Complete());

        // A house larger than the per-cycle cap: the sweep continues on the next cycle instead of restarting.
        cursor.Begin(5, 0);
        for (std::size_t i = 0; i < 2; ++i)   // cycle one, cap 2
            cursor.Step();
        CHECK(cursor.examined == 2);
        CHECK(cursor.Index() == 2 && !cursor.Complete());
        cursor.examined = 0;                  // cycle two
        CHECK(cursor.Index() == 2);
        for (std::size_t i = 0; i < 3; ++i)
            cursor.Step();
        CHECK(cursor.Complete());
    }

    // A finished house is finished before its index is read again (review: a completed sweep restarted the same
    // house indefinitely). One pass per house per cycle, and the next house is reached.
    {
        CHECK(NextBuyScanAction(false, true, 0) == BuyScanAction::Finish);
        CHECK(NextBuyScanAction(true, true, 5) == BuyScanAction::Finish);
        CHECK(NextBuyScanAction(false, false, 0) == BuyScanAction::Index);
        CHECK(NextBuyScanAction(true, false, 5) == BuyScanAction::Examine);
        // An index that holds no id is never examined: it is read again (and then finishes) instead.
        CHECK(NextBuyScanAction(true, false, 0) == BuyScanAction::Index);

        // The scan loop over two houses: the first has three listings and no candidate, the second one candidate.
        struct House { std::size_t size; std::size_t candidateAt; BuyScanCursor cursor; bool indexed = false;
                       bool done = false; std::size_t examined = 0; std::size_t candidates = 0; };
        std::vector<House> houses = { { 3, std::size_t(-1), {} }, { 2, 1, {} } };
        std::size_t houseIndex = 0;
        std::size_t steps = 0;
        std::size_t indexReads = 0;
        while (houseIndex < houses.size() && steps < 1000)
        {
            ++steps;
            House& h = houses[houseIndex];
            switch (NextBuyScanAction(h.indexed, h.done, h.cursor.size))
            {
                case BuyScanAction::Finish:
                    h.done = false;
                    ++houseIndex;
                    break;
                case BuyScanAction::Index:
                    ++indexReads;
                    h.cursor.Begin(h.size, 0);
                    {
                        BuyIndexRead const read = AfterIndexRead(h.cursor);
                        h.indexed = read.indexed;
                        h.done = read.doneThisCycle;
                    }
                    break;
                case BuyScanAction::Examine:
                {
                    std::size_t const id = h.cursor.Index();
                    h.cursor.Step();
                    ++h.examined;
                    if (h.cursor.Complete())
                    {
                        h.indexed = false;
                        h.done = true;
                    }
                    if (id == h.candidateAt)
                        ++h.candidates;
                    break;
                }
            }
        }
        CHECK(houseIndex == houses.size());          // the cycle ends: it reached the second house and finished
        CHECK(houses[0].examined == 3);              // one pass over the first house, not a second
        CHECK(houses[1].examined == 2 && houses[1].candidates == 1);
        CHECK(indexReads == 2);                      // each house's index read once this cycle
        CHECK(!houses[0].indexed && !houses[1].indexed);  // the next cycle reads them again
    }

    // An empty house never leaves a usable index behind (review: the next cycle examined an empty vector). Reading
    // its index marks it done without marking it indexed, and the resumed pass has no id to examine.
    {
        BuyScanCursor cursor;
        cursor.Begin(0, 0);
        BuyIndexRead const empty = AfterIndexRead(cursor);
        CHECK(!empty.indexed);
        CHECK(empty.doneThisCycle);
        CHECK(NextBuyScanAction(empty.indexed, empty.doneThisCycle, 0) == BuyScanAction::Finish);

        // A one-listing index is marked usable but not done, and its single id is examined once.
        cursor.Begin(1, 0);
        BuyIndexRead const one = AfterIndexRead(cursor);
        CHECK(one.indexed && !one.doneThisCycle);
        CHECK(NextBuyScanAction(one.indexed, one.doneThisCycle, 1) == BuyScanAction::Examine);
    }

    // A gone auction row is the delete landing, not a completed payout: the pins the core's retry can split the
    // transaction at, so the sale is finished only when both payout mails are in the database (review: the delete
    // alone was read as paid).
    {
        // Split at the delete: the row is gone, neither payout committed. The seller is paid first, then the
        // bidder, and only then is the sale done.
        CHECK(NextPayoutAction(/*soldMail*/ false, /*refundDue*/ true, /*refundMail*/ false) == PayoutAction::SendSold);
        CHECK(NextPayoutAction(false, true, true) == PayoutAction::SendSold);
        CHECK(NextPayoutAction(true, true, false) == PayoutAction::SendRefund);
        CHECK(NextPayoutAction(true, true, true) == PayoutAction::Done);
        // No outbid bidder: the sold mail is all that is owed.
        CHECK(NextPayoutAction(false, false, false) == PayoutAction::SendSold);
        CHECK(NextPayoutAction(true, false, false) == PayoutAction::Done);
        // A gone row never finishes a sale while a payout is missing, whatever the split point was.
        for (bool refundDue : { false, true })
            for (int mask = 0; mask < 4; ++mask)
            {
                bool const sold = (mask & 1) != 0;
                bool const refund = (mask & 2) != 0;
                bool const done = NextPayoutAction(sold, refundDue, refund) == PayoutAction::Done;
                CHECK(done == (sold && (!refundDue || refund)));
            }
    }

    // A held auction that cannot be read back this tick must not hold up the ones behind it (review: a failed
    // read-back stranded every later resolved buyout out of the live house until the front one answered). Each
    // entry is independent; only the tick's read budget stops entries behind it.
    {
        auto slot = [](bool commitReady, bool retryDue) { SettlementSlot s; s.commitReady = commitReady; s.retryDue = retryDue; return s; };

        std::vector<bool> plan = SettlementReadPlan({}, 4);
        CHECK(plan.empty());

        // The front has no answer yet, the second backs off, the third is ready: the third is read this pass.
        plan = SettlementReadPlan({ slot(false, true), slot(true, false), slot(true, true) }, 4);
        CHECK(plan.size() == 3);
        CHECK(!plan[0] && !plan[1] && plan[2]);

        // A waiting entry does not spend the read budget: two due entries behind it are both read.
        plan = SettlementReadPlan({ slot(false, true), slot(true, true), slot(true, true) }, 2);
        CHECK(!plan[0] && plan[1] && plan[2]);

        // The budget caps the reads in queue order; the rest keep their place for the next tick.
        plan = SettlementReadPlan({ slot(true, true), slot(true, true), slot(true, true) }, 2);
        CHECK(plan[0] && plan[1] && !plan[2]);
        plan = SettlementReadPlan({ slot(true, true), slot(true, true), slot(true, true) }, 0);
        CHECK(!plan[0] && !plan[1] && !plan[2]);

        // A backed-off entry does not spend the budget either.
        plan = SettlementReadPlan({ slot(true, false), slot(true, true) }, 1);
        CHECK(!plan[0] && plan[1]);
    }

    // The split a reconnect makes (the pinned core retries a statement on a new autocommit connection): the
    // statements before the loss roll back, the one that hit it and every later one commit on their own. With the
    // auction delete LAST (the order StepBuyOne appends), an auction row still present after a true answer means
    // no payout committed, so the Restore verdict can never pay twice. With the delete first (the old order) the
    // same split leaves the row and a committed payout - the review's reconnect finding.
    {
        enum Stmt { Refund, SoldMail, DeleteAuction };
        auto restoreIsSafe = [](std::vector<Stmt> const& order)
        {
            for (std::size_t split = 0; split <= order.size(); ++split)   // split == size: the COMMIT was lost
            {
                bool rowPresent = true;
                bool paid = false;
                for (std::size_t i = split; i < order.size(); ++i)       // the committed tail
                {
                    if (order[i] == DeleteAuction)
                        rowPresent = false;
                    else
                        paid = true;
                }
                if (rowPresent && paid)
                    return false;   // the read-back would restore a listing whose payout landed
            }
            return true;
        };
        CHECK(restoreIsSafe({ Refund, SoldMail, DeleteAuction }));
        CHECK(!restoreIsSafe({ DeleteAuction, Refund, SoldMail }));
    }

    // The journal probe: never with the buyer off, and at most once per retry interval after a failed lookup.
    {
        JournalProbeGate gate;
        std::uint64_t const t0 = 1000000;

        CHECK(!gate.Due(false, t0));   // buyer off: information_schema is not touched at all
        CHECK(gate.Due(true, t0));     // buyer on: the first probe is due

        gate.Missed(t0);
        CHECK(!gate.Due(true, t0));
        CHECK(!gate.Due(true, t0 + JournalProbeGate::kRetryMs - 1));
        CHECK(!gate.Due(false, t0 + JournalProbeGate::kRetryMs));
        CHECK(gate.Due(true, t0 + JournalProbeGate::kRetryMs));

        gate.Reset();
        CHECK(gate.Due(true, t0));     // a reload asks again now
    }

    std::printf("PASS: %d checks\n", checks);
    return 0;
}
