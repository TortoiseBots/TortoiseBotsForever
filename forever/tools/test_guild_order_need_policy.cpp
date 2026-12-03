// Standalone checks for the guild-order need-list policy
// (runtime/GuildOrderNeedPolicy.h): merging a missing material, telling the
// giver once per new fact, shrinking as the items arrive and resuming a
// parked row. No core or database types are involved, so this builds with
// plain g++.
#include "runtime/GuildOrderNeedPolicy.h"
#include "runtime/GuildOrderWorkPolicy.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace TortoiseBots::GuildOrders;

static int g_failed = 0;

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++g_failed; \
    } \
} while (0)

static bool SameList(std::vector<NeedItem> const& list, std::vector<NeedItem> const& want)
{
    return NeedItemsEqual(list, want);
}

int main()
{
    // A new id goes to the back; an existing one keeps its place and only
    // grows to the larger count.
    {
        std::vector<NeedItem> need;
        MergeNeedItem(need, 2319, 4);
        MergeNeedItem(need, 2320, 2);
        MergeNeedItem(need, 2319, 2);
        CHECK(SameList(need, { { 2319, 4 }, { 2320, 2 } }));
        MergeNeedItem(need, 2319, 6);
        CHECK(SameList(need, { { 2319, 6 }, { 2320, 2 } }));
        MergeNeedItem(need, 0, 5);
        MergeNeedItem(need, 2319, 0);
        CHECK(SameList(need, { { 2319, 6 }, { 2320, 2 } }));
    }

    // The giver hears about a new item or a larger count, never a repeat or a
    // shrink.
    {
        std::string const empty;
        std::vector<NeedItem> const list{ { 2319, 4 }, { 2320, 2 } };
        CHECK(NeedListNeedsWhisper(empty, list));
        std::string const told = NeedWhisperTokenUnion(empty, list);
        CHECK(!NeedListNeedsWhisper(told, list));
        CHECK(NeedListNeedsWhisper(told, { { 2319, 5 }, { 2320, 2 } }));
        CHECK(NeedListNeedsWhisper(told, { { 2319, 4 }, { 2320, 2 }, { 2321, 1 } }));
        CHECK(!NeedListNeedsWhisper(told, { { 2319, 3 } }));
        CHECK(!NeedListNeedsWhisper(told, {}));
        CHECK(SameList(ParseNeedItems(told), list));
        std::string const merged = NeedWhisperTokenUnion(told, { { 2320, 7 } });
        CHECK(SameList(ParseNeedItems(merged), { { 2319, 4 }, { 2320, 7 } }));
    }

    // Arrivals shrink what is still asked for, and only those.
    {
        std::vector<NeedItem> const need{ { 2319, 6 }, { 2320, 2 }, { 2321, 1 } };
        std::vector<NeedArrival> arrivals{
            { 2319, 6, 2 },  // partial: 4 more
            { 2320, 2, 2 },  // full: leaves
            { 9999, 1, 5 },  // not on the list
        };
        CHECK(SameList(ShrinkNeedItems(need, arrivals), { { 2319, 4 }, { 2321, 1 } }));
        CHECK(SameList(ShrinkNeedItems(need, {}), need));
        std::vector<NeedArrival> all{ { 2319, 6, 6 }, { 2320, 2, 2 }, { 2321, 1, 1 } };
        CHECK(ShrinkNeedItems(need, all).empty());
        CHECK(NeedListResumes(true, {}));
        CHECK(!NeedListResumes(true, { { 2319, 1 } }));
        CHECK(!NeedListResumes(false, {}));
    }

    // A parked row waits; a working row with a list still runs. The whisper
    // goes once, on either state, as soon as the list exists.
    {
        CHECK(NeedWhisperDue(OrderState::Working, OrderReason::None, true, false));
        CHECK(NeedWhisperDue(OrderState::Waiting, OrderReason::NeedItems, true, false));
        CHECK(!NeedWhisperDue(OrderState::Waiting, OrderReason::NeedItems, true, true));
        CHECK(!NeedWhisperDue(OrderState::Waiting, OrderReason::BankDenied, true, false));
        CHECK(!NeedWhisperDue(OrderState::Working, OrderReason::None, false, false));
        CHECK(!NeedWhisperDue(OrderState::Done, OrderReason::None, true, false));
    }

    // The slow ladder check is due only after its window.
    {
        CHECK(!NeedLadderCheckDue(1000, 1000));
        CHECK(!NeedLadderCheckDue(1000 + kNeedLadderCheckMs - 1, 1000));
        CHECK(NeedLadderCheckDue(1000 + kNeedLadderCheckMs, 1000));
    }

    // A dead-end reason belongs to the leg, not to the row.
    {
        CHECK(ResetDeadEndReasonOnWorking(OrderReason::NoSource) == OrderReason::None);
        CHECK(ResetDeadEndReasonOnWorking(OrderReason::BankDenied) == OrderReason::None);
        CHECK(ResetDeadEndReasonOnWorking(OrderReason::BagsFull) == OrderReason::BagsFull);
    }

    // What a no-source tick does. A farm order was given its own item to
    // gather, so it never parks on the need list asking the giver for it: with
    // no source it ends as a refusal. A craft order asks the giver as before.
    {
        CHECK(DecideSourceFailure(OrderType::Farm, 5, false) == SourceFailureAction::Refuse);
        CHECK(DecideSourceFailure(OrderType::Farm, 5, false) != SourceFailureAction::NeedList);
        CHECK(DecideSourceFailure(OrderType::Craft, 5, false) == SourceFailureAction::NeedList);
        CHECK(DecideSourceFailure(OrderType::Buy, 1, false) == SourceFailureAction::NeedList);
        // A row waiting on its delivery keeps the old refusal, not the list.
        CHECK(DecideSourceFailure(OrderType::Craft, 0, false) == SourceFailureAction::Refuse);
        CHECK(DecideSourceFailure(OrderType::Farm, 0, false) == SourceFailureAction::Refuse);
    }

    // A login's first ticks run before the engine attaches: the row retries
    // instead of judging a bot that cannot read its plan yet, whatever the
    // order type.
    {
        CHECK(DecideSourceFailure(OrderType::Farm, 5, true) == SourceFailureAction::Retry);
        CHECK(DecideSourceFailure(OrderType::Craft, 5, true) == SourceFailureAction::Retry);
        CHECK(DecideSourceFailure(OrderType::Buy, 5, true) == SourceFailureAction::Retry);
        CHECK(DecideSourceFailure(OrderType::Farm, 0, true) == SourceFailureAction::Refuse);
        CHECK(kSourceWaitAfterLoginMs >= 10 * 1000);
    }

    if (g_failed)
    {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("PASS: test_guild_order_need_policy\n");
    return 0;
}
