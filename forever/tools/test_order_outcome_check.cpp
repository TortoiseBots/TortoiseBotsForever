// Standalone test of the module's per-order outcome ring (forever/src/host/TbOrderOutcomePure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_order_outcome_check.cpp -o /tmp/test_order_outcome_check && /tmp/test_order_outcome_check
// The ring is what h3::OrderOutcome(seq) reads and the provider's outcomes(seqs) answers from (SPEC-forever-lua-bot-api.md section 7,
// item 4): the latest word per order, bounded, and an unknown seq is never invented.
#include "forever/src/host/TbOrderOutcomePure.h"

#include <cstdio>
#include <string>

namespace h3 = TortoiseBots::h3;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void TestPushAndFind()
{
    h3::OrderOutcomeRing ring;
    std::string word = "unread";
    CHECK(!ring.Find(7, word));
    CHECK(word == "unread");   // an unknown seq does not touch the answer

    ring.Push(7, "queued");
    CHECK(ring.Find(7, word) && word == "queued");
    CHECK(ring.Size() == 1);

    // A long order: still running, then applied. The ring keeps the LATEST word, not both.
    ring.Push(7, "ok");
    CHECK(ring.Find(7, word) && word == "ok");
    CHECK(ring.Size() == 1);

    // An interrupt that keeps trying, then lands.
    ring.Push(8, "pending:interrupt");
    CHECK(ring.Find(8, word) && word == "pending:interrupt");
    ring.Push(8, "ok");
    CHECK(ring.Find(8, word) && word == "ok");

    // A failure word keeps its detail.
    ring.Push(9, "fail:too-far the target is 60 yd away");
    CHECK(ring.Find(9, word) && word == "fail:too-far the target is 60 yd away");
}

static void TestSeqZeroIsNeverStored()
{
    h3::OrderOutcomeRing ring;
    ring.Push(0, "ok");   // a synchronous verb's verdict is the answer; it has no sequence
    std::string word;
    CHECK(ring.Size() == 0);
    CHECK(!ring.Find(0, word));
}

static void TestBounded()
{
    h3::OrderOutcomeRing ring;
    for (uint32_t seq = 1; seq <= h3::OrderOutcomeRing::kCapacity; ++seq)
        ring.Push(seq, "ok");
    CHECK(ring.Size() == h3::OrderOutcomeRing::kCapacity);
    std::string word;
    CHECK(ring.Find(1, word) && word == "ok");
    CHECK(ring.Evicted() == 0);

    // One more order: the oldest seq goes, and its ticket ends at once with a terminal word instead of the engine's `lost` timeout.
    ring.Push(h3::OrderOutcomeRing::kCapacity + 1, "ok");
    CHECK(ring.Size() == h3::OrderOutcomeRing::kCapacity);
    CHECK(ring.Evicted() == 1);
    CHECK(ring.Find(1, word) && word == h3::OrderOutcomeRing::kEvictedResult);
    CHECK(ring.Find(h3::OrderOutcomeRing::kCapacity + 1, word) && word == "ok");

    // Updating a seq already in the ring never evicts anything.
    ring.Push(h3::OrderOutcomeRing::kCapacity + 1, "fail:cancelled");
    CHECK(ring.Size() == h3::OrderOutcomeRing::kCapacity);
    CHECK(ring.Evicted() == 1);
    CHECK(ring.Find(h3::OrderOutcomeRing::kCapacity + 1, word) && word == "fail:cancelled");

    // A seq the ring never held is still unknown (a synchronous verb, or a number from another source).
    CHECK(!ring.Find(h3::OrderOutcomeRing::kCapacity + 2, word));

    ring.Clear();
    CHECK(ring.Size() == 0);
    CHECK(ring.Evicted() == 0);
    CHECK(!ring.Find(h3::OrderOutcomeRing::kCapacity, word));
}

static void TestEvictedMemoryStaysBounded()
{
    h3::OrderOutcomeRing ring;
    uint32_t seq = 0;
    uint32_t const total = h3::OrderOutcomeRing::kCapacity + h3::OrderOutcomeRing::kEvictedCapacity + 10;
    for (seq = 1; seq <= total; ++seq)
        ring.Push(seq, "ok");
    CHECK(ring.Size() == h3::OrderOutcomeRing::kCapacity);
    CHECK(ring.Evicted() == h3::OrderOutcomeRing::kEvictedCapacity);
    std::string word;
    // The oldest evicted seq has fallen out of the evicted memory too: it is unknown again, never a word the ring never had.
    CHECK(!ring.Find(1, word));
    CHECK(ring.Find(h3::OrderOutcomeRing::kCapacity + 1, word) && word == h3::OrderOutcomeRing::kEvictedResult);
    CHECK(ring.Find(total, word) && word == "ok");
}

int main()
{
    TestPushAndFind();
    TestSeqZeroIsNeverStored();
    TestBounded();
    TestEvictedMemoryStaysBounded();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
