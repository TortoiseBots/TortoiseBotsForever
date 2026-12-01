// Standalone test for the empty-slot backstop rule: a slot the normal gear
// pass left empty takes the best candidate that passes every hard gate, and
// the ranking is deterministic.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_gear_empty_slot_policy.cpp -o /tmp/test_gear_empty_slot_policy
//   /tmp/test_gear_empty_slot_policy

#include "../runtime/policy/gear/EmptySlotFillPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots::gear;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static EmptySlotCandidate Candidate(std::uint32_t id, std::uint32_t ilvl, std::uint32_t req,
    std::uint32_t quality, bool effect = true, bool provenance = true, bool equippable = true,
    bool pairedDuplicate = false)
{
    EmptySlotCandidate c;
    c.itemId = id;
    c.itemLevel = ilvl;
    c.requiredLevel = req;
    c.quality = quality;
    c.hasEffect = effect;
    c.passesProvenance = provenance;
    c.equippable = equippable;
    c.pairedDuplicate = pairedDuplicate;
    return c;
}

int main()
{
    EmptySlotGates gates;
    gates.botLevel = 60;
    gates.maxItemLevel = 61;
    gates.minQuality = 2;
    gates.maxQuality = 4;

    // A plain legal ring fills the slot.
    CHECK(EmptySlotAccepts(gates, Candidate(100, 58, 55, 3)));
    // Required level above the bot is a hard no.
    CHECK(!EmptySlotAccepts(gates, Candidate(101, 58, 61, 3)));
    // The configured item-level cap wins.
    CHECK(!EmptySlotAccepts(gates, Candidate(102, 62, 55, 3)));
    // The bot's level + 10 is a second ceiling (a low-level ring/neck trap).
    gates.botLevel = 5;
    gates.maxItemLevel = 26;
    CHECK(!EmptySlotAccepts(gates, Candidate(103, 20, 3, 3)));
    CHECK(EmptySlotAccepts(gates, Candidate(104, 15, 3, 3)));
    gates.botLevel = 60;
    gates.maxItemLevel = 61;

    // The quality band is inclusive on both ends and excludes both sides.
    CHECK(EmptySlotAccepts(gates, Candidate(110, 58, 55, 2)));
    CHECK(EmptySlotAccepts(gates, Candidate(111, 58, 55, 4)));
    CHECK(!EmptySlotAccepts(gates, Candidate(112, 58, 55, 1)));
    CHECK(!EmptySlotAccepts(gates, Candidate(113, 58, 55, 5)));

    // Provenance, the paired ring/trinket copy, the core equip check and a
    // real effect are hard gates.
    CHECK(!EmptySlotAccepts(gates, Candidate(120, 58, 55, 3, true, false)));
    CHECK(!EmptySlotAccepts(gates, Candidate(121, 58, 55, 3, true, true, true, true)));
    CHECK(!EmptySlotAccepts(gates, Candidate(122, 58, 55, 3, true, true, false)));
    CHECK(!EmptySlotAccepts(gates, Candidate(123, 58, 55, 3, false)));

    // Ranking: highest item level, then quality, then the lower id; accepted
    // only. Input order never leaks into the result.
    std::vector<EmptySlotCandidate> cands = {
        Candidate(300, 58, 55, 3),
        Candidate(310, 60, 55, 2),
        Candidate(320, 60, 55, 4),
        Candidate(330, 59, 55, 4),
        Candidate(340, 58, 55, 3, false),  // no effect
        Candidate(350, 58, 55, 5),         // quality above the band
    };
    std::vector<std::size_t> ranked = RankEmptySlotCandidates(gates, cands);
    CHECK(ranked.size() == 4);
    CHECK(ranked[0] == 2); // ilvl 60, quality 4
    CHECK(ranked[1] == 1); // ilvl 60, quality 2
    CHECK(ranked[2] == 3); // ilvl 59
    CHECK(ranked[3] == 0); // ilvl 58, quality 3 beats id 340's no-effect/quality, id order is 300

    // Equal item level and quality: the lower item id wins whatever the order.
    std::vector<EmptySlotCandidate> tie = { Candidate(410, 60, 55, 4), Candidate(400, 60, 55, 4) };
    ranked = RankEmptySlotCandidates(gates, tie);
    CHECK(ranked.size() == 2 && ranked[0] == 1 && ranked[1] == 0);

    // Nothing accepted: an empty ranking, not a fallback.
    gates.minQuality = 0;
    gates.maxQuality = 0;
    CHECK(RankEmptySlotCandidates(gates, cands).empty());

    std::printf("OK: %d checks\n", checks);
    return 0;
}
