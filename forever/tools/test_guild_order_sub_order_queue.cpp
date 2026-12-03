// Behavioural checks of runtime/GuildOrderSubOrderQueue.h next to the pure
// sub-order policy and cancel-deposit rules: queue dedup, the rotated drain,
// retry/slice bookkeeping, depth and loop gates, candidate ranking, and the
// detach decision a branch cancel makes for a child already holding stock.
// Build & run from repo root (forever/tools/test_guild_order_sub_order_wiring.py
// builds it):
//   g++ -std=c++20 -O1 -Wall -Wextra -I . forever/tools/test_guild_order_sub_order_queue.cpp
//       -o /tmp/test_sub_order_queue
#include "runtime/GuildOrderCancelDepositPolicy.h"
#include "runtime/GuildOrderSubOrderQueue.h"

#include <cstdio>
#include <vector>

using namespace TortoiseBots::GuildOrders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main()
{
    // One request per (parent, item); a repeat keeps the larger count and the
    // original queue time, so a retry never restarts the staleness window.
    {
        SubOrderQueue queue;
        CHECK(queue.Empty());
        CHECK(queue.Queue(10, 100, 2, 1000));
        CHECK(queue.Queue(10, 100, 5, 2000));
        CHECK(queue.Size() == 1);
        std::vector<QueuedSubOrder> due = queue.TakeDue(1000);
        CHECK(due.size() == 1);
        CHECK(due[0].count == 5);
        CHECK(due[0].queuedAtMs == 1000);
        CHECK(queue.Empty());
    }

    // A retry is not due before its next try; the scan it carries survives.
    {
        SubOrderQueue queue;
        CHECK(queue.Queue(7, 42, 1, 100));
        std::vector<QueuedSubOrder> due = queue.TakeDue(100);
        CHECK(due.size() == 1);
        SubOrderScanState scan;
        scan.lastMember = 55;
        scan.scanStart = 33;
        scan.bestGuid = 44;
        scan.bestRank = 3;
        scan.bestCanMake = true;
        scan.sawBusyUsable = true;
        scan.busyScans = 2;
        queue.Retry(7, 42, 1, 46000, due[0].queuedAtMs, scan);
        CHECK(queue.TakeDue(45999).empty());
        due = queue.TakeDue(46000);
        CHECK(due.size() == 1);
        CHECK(due[0].scan.lastMember == 55);
        CHECK(due[0].scan.scanStart == 33);
        CHECK(due[0].scan.bestGuid == 44);
        CHECK(due[0].scan.bestRank == 3);
        CHECK(due[0].scan.bestCanMake);
        CHECK(due[0].scan.sawBusyUsable);
        CHECK(due[0].scan.busyScans == 2);
    }

    // Drain order is (parent, item), and the request the last drain finished
    // on no longer leads: the next one gets the tick's planner budget.
    {
        SubOrderQueue queue;
        CHECK(queue.Queue(10, 300, 1, 0));
        CHECK(queue.Queue(10, 100, 1, 0));
        CHECK(queue.Queue(5, 900, 1, 0));
        std::vector<QueuedSubOrder> due = queue.TakeDue(0);
        CHECK(due.size() == 3);
        CHECK(due[0].parentBotGuidLow == 5 && due[0].itemId == 900);
        CHECK(due[1].parentBotGuidLow == 10 && due[1].itemId == 100);
        CHECK(due[2].parentBotGuidLow == 10 && due[2].itemId == 300);
        queue.NoteDrained(10, 100);
        CHECK(queue.Queue(5, 900, 1, 0));
        CHECK(queue.Queue(10, 100, 1, 0));
        CHECK(queue.Queue(10, 300, 1, 0));
        due = queue.TakeDue(0);
        CHECK(due.size() == 3);
        CHECK(due[0].parentBotGuidLow == 10 && due[0].itemId == 300);
    }

    // Clearing a parent leaves another parent's request alone.
    {
        SubOrderQueue queue;
        CHECK(queue.Queue(1, 10, 1, 0));
        CHECK(queue.Queue(2, 20, 1, 0));
        queue.Clear(1);
        CHECK(queue.Size() == 1);
        std::vector<QueuedSubOrder> due = queue.TakeDue(0);
        CHECK(due.size() == 1 && due[0].parentBotGuidLow == 2);
    }

    // A queued request covers its item only inside the staleness window; a
    // request that never found a worker must not hide the item forever.
    {
        SubOrderQueue queue;
        CHECK(queue.Queue(4, 77, 2, 1000));
        CHECK(queue.FreshCount(4, 1000) == 1);
        CHECK(queue.FreshCount(4, 1000 + kQueuedSubOrderStaleMs - 1) == 1);
        CHECK(queue.FreshCount(4, 1000 + kQueuedSubOrderStaleMs) == 0);
        std::vector<uint32_t> items = queue.FreshItems(4, 2000);
        CHECK(items.size() == 1 && items[0] == 77);
        CHECK(queue.FreshItems(5, 2000).empty());
        // The staleness window is wrap-safe: a queue time after the wrap still
        // counts as fresh when the elapsed span is short.
        SubOrderQueue wrapped;
        CHECK(wrapped.Queue(4, 77, 2, UINT32_MAX - 100));
        CHECK(wrapped.FreshCount(4, 50) == 1);
    }

    // Depth counts the parent as 1 and stops a fourth level.
    {
        CHECK(SubOrderBranchDepth(1) == 2);
        CHECK(SubOrderDepthAllows(1, 3));
        CHECK(SubOrderDepthAllows(2, 3));
        CHECK(!SubOrderDepthAllows(3, 3));
    }

    // A branch never requests its own item twice, but siblings may run other
    // components in parallel.
    {
        uint32_t branch[] = { 100, 200 };
        CHECK(SubOrderLoopFree(300, branch, 2));
        CHECK(!SubOrderLoopFree(200, branch, 2));
        CHECK(!SubOrderLoopFree(0, branch, 2));
        CHECK(SubOrderLoopFree(300, nullptr, 0));
    }

    // A roster scan split by the planner budget resumes where it stopped and
    // completes only after every member was looked at once.
    {
        std::vector<uint32_t> roster{ 100, 200, 300, 400, 500 };
        SubOrderScanPlan plan = PlanSubOrderScan(roster.data(), roster.size(), 0, 0);
        CHECK(!plan.empty);
        CHECK(plan.remaining == roster.size());
        SubOrderScanCursor cursor = AdvanceSubOrderScan(roster.data(), roster.size(), plan, 0, 2);
        CHECK(!cursor.complete);
        CHECK(cursor.lastGuid == 200);
        CHECK(cursor.startGuid == 100);
        plan = PlanSubOrderScan(roster.data(), roster.size(), cursor.lastGuid, cursor.startGuid);
        CHECK(plan.begin == 2);
        CHECK(plan.remaining == 3);
        cursor = AdvanceSubOrderScan(roster.data(), roster.size(), plan, cursor.lastGuid, 3);
        CHECK(cursor.complete);
    }

    // Candidate rank: a free gatherer beats a maker, a maker beats a plain
    // farmer, and busy rows never rank.
    {
        SubOrderCandidate gatherer{};
        gatherer.botGuidLow = 2;
        gatherer.online = true;
        gatherer.canFarm = true;
        gatherer.gathers = true;
        SubOrderCandidate maker{};
        maker.botGuidLow = 1;
        maker.online = true;
        maker.canMake = true;
        SubOrderCandidate farmer{};
        farmer.online = true;
        farmer.canFarm = true;
        SubOrderCandidate busy = maker;
        busy.hasOrder = true;
        CHECK(SubOrderCandidateRank(gatherer) == 3);
        CHECK(SubOrderCandidateRank(maker) == 2);
        CHECK(SubOrderCandidateRank(farmer) == 1);
        CHECK(SubOrderCandidateRank(busy) < 0);

        SubOrderScanBest best;
        NoteSubOrderCandidate(best, maker);
        CHECK(best.guid == maker.botGuidLow);
        NoteSubOrderCandidate(best, gatherer);
        CHECK(best.guid == gatherer.botGuidLow);
        CHECK(best.rank == 3);
        CHECK(ClassifySubOrderScan(best) == SubOrderPick::Take);

        SubOrderScanBest onlyBusy;
        busy.keepHolder = false;
        busy.canMake = true;
        NoteSubOrderCandidate(onlyBusy, busy);
        CHECK(ClassifySubOrderScan(onlyBusy) == SubOrderPick::Queued);
        CHECK(ClassifySubOrderScan(onlyBusy, kSubOrderBusyScanLimit) == SubOrderPick::None);
    }

    // Branch cancel: a child holding enough stock detaches and still delivers;
    // one with nothing in its bags is dropped.
    {
        CHECK(CancelledChildDeposits(OrderState::Working, OrderReason::None, 0, 4, 0, 4));
        CHECK(CancelledChildDeposits(OrderState::Working, OrderReason::None, 2, 2, 0, 4));
        CHECK(CancelledChildDeposits(OrderState::Delivering, OrderReason::None, 0, 0, 0, 4));
        CHECK(!CancelledChildDeposits(OrderState::Working, OrderReason::None, 4, 0, 0, 4));
        CHECK(!CancelledChildDeposits(OrderState::Working, OrderReason::None, 0, 0, 0, 4));
        CHECK(!CancelledChildDeposits(OrderState::Cant, OrderReason::NoSource, 0, 4, 0, 4));
    }

    if (failures)
    {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("OK: sub-order queue, scan, rank and cancel rules\n");
    return 0;
}
