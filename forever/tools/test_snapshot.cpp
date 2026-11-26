// Pure tests for `.tb snapshot` (#323): host/TbSnapshotPure.h and the spawn-kit ledger it reads
// (host/gear/TbGearOrigin.h). Every check here runs without a core, a server or an engine.
// Build & run:
//   g++ -std=c++17 -O0 -Iforever/src forever/tools/test_snapshot.cpp -o /tmp/test_snapshot && /tmp/test_snapshot
#include "host/TbSnapshotPure.h"
#include "host/gear/TbGearOrigin.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace TortoiseBots::snap;

namespace
{
bool ParseOk(std::vector<std::string> const& words, std::size_t pos, Paging& paging)
{
    std::string code, detail;
    bool const ok = ParsePaging(words, pos, paging, code, detail);
    assert(ok);
    assert(code.empty() && detail.empty());
    return ok;
}

void ParseBad(std::vector<std::string> const& words, std::size_t pos, std::string const& wantCode)
{
    Paging paging;
    std::string code, detail;
    bool const ok = ParsePaging(words, pos, paging, code, detail);
    assert(!ok);
    assert(code == wantCode);
    assert(!detail.empty());
}
}

int main()
{
    // ---- the published bounds: five bots a page unless asked otherwise, never more than ten ----
    static_assert(kDefaultLimit == 5, "the default page size is published as five");
    static_assert(kMaxLimit == 10, "a page is bounded at ten bots");
    static_assert(kMaxPage == 1000, "pages count to 1000");

    // ---- the paging words: both optional, each once, in range ----
    {
        Paging paging;
        ParseOk({}, 0, paging);
        assert(paging.limit == kDefaultLimit);
        assert(paging.page == 1);
    }
    {
        Paging paging;
        ParseOk({"limit=3"}, 0, paging);
        assert(paging.limit == 3 && paging.page == 1);
    }
    {
        Paging paging;
        ParseOk({"page=2"}, 0, paging);
        assert(paging.limit == kDefaultLimit && paging.page == 2);
    }
    {
        // The address occupies the words before pos; paging starts at pos.
        Paging paging;
        ParseOk({"Mtank", "page=3", "limit=10"}, 1, paging);
        assert(paging.page == 3 && paging.limit == kMaxLimit);
    }
    {
        // Bounds: 1..10 bots a call, pages from 1.
        Paging paging;
        ParseOk({"limit=1", "page=1"}, 0, paging);
        assert(paging.limit == 1 && paging.page == 1);
        ParseOk({"limit=10", "page=1000"}, 0, paging);
        assert(paging.limit == 10 && paging.page == kMaxPage);
    }
    ParseBad({"limit=0"}, 0, "bad-argument");
    ParseBad({"limit=11"}, 0, "bad-argument");
    ParseBad({"limit="}, 0, "bad-argument");
    ParseBad({"limit=two"}, 0, "bad-argument");
    ParseBad({"limit=-1"}, 0, "bad-argument");
    ParseBad({"page=0"}, 0, "bad-argument");
    ParseBad({"page=1001"}, 0, "bad-argument");
    ParseBad({"limit=2", "limit=3"}, 0, "bad-argument");
    ParseBad({"page=2", "page=2"}, 0, "bad-argument");
    ParseBad({"page=2", "extra"}, 0, "unexpected-argument");

    // ---- the whole reply is bounded: `limit=` caps the bots, not the records one bot's config can produce ----
    static_assert(kMaxReplyRows >= 10 * (1 + 44 + 19),
        "a ten-bot page of the largest build, its headers and every worn slot fits");
    {
        // An oversized talent vector stops at the row budget, not at whatever the config holds. The bot's own header is
        // a record too, so one fewer talent row fits.
        BotRows const rows = FitBot(5000, 0, kMaxReplyRows);
        assert(rows.shown);
        assert(rows.talents == kMaxReplyRows - 1);
        assert(rows.items == 0);
        assert(rows.omitted == 5000 - (kMaxReplyRows - 1));
    }
    {
        // Talent rows come first, then item rows; whatever does not fit is counted as omitted.
        BotRows const rows = FitBot(3, 4, 5);   // header + 3 talents + 1 item
        assert(rows.shown && rows.talents == 3 && rows.items == 1 && rows.omitted == 3);
    }
    {
        // No record slot left: the bot contributes even no header, and its header and rows are all omissions.
        BotRows const rows = FitBot(3, 4, 0);
        assert(!rows.shown && rows.talents == 0 && rows.items == 0 && rows.omitted == 1 + 3 + 4);
    }
    {
        BotRows const rows = FitBot(3, 4, 100);
        assert(rows.shown && rows.talents == 3 && rows.items == 4 && rows.omitted == 0);
    }
    {
        // Ten bots whose configs each hold 5,000 talents: the emitted records, headers included, never pass the budget,
        // and every record the reply left out is counted exactly once.
        std::size_t left = kMaxReplyRows, emitted = 0, omitted = 0;
        for (int bot = 0; bot < 10; ++bot)
        {
            BotRows const rows = FitBot(5000, 19, left);
            std::size_t const used = (rows.shown ? 1 : 0) + rows.talents + rows.items;
            emitted += used;
            omitted += rows.omitted;
            left -= used;
        }
        assert(emitted == kMaxReplyRows);
        assert(left == 0);
        assert(omitted == 10 * (1 + 5000 + 19) - emitted);
    }

    // ---- the page a call shows ----
    {
        Page const p = Slice(0, Paging{});
        assert(p.begin == 0 && p.end == 0 && !p.more);
    }
    {
        Page const p = Slice(3, Paging{});
        assert(p.begin == 0 && p.end == 3 && !p.more);
    }
    {
        Paging paging;
        paging.limit = 5;
        paging.page = 1;
        Page const p = Slice(12, paging);
        assert(p.begin == 0 && p.end == 5 && p.more);
    }
    {
        Paging paging;
        paging.limit = 5;
        paging.page = 3;
        Page const p = Slice(12, paging);
        assert(p.begin == 10 && p.end == 12 && !p.more);
    }
    {
        // A page past the end is empty, not an error: the end line still says how many bots there are.
        Paging paging;
        paging.limit = 5;
        paging.page = 4;
        Page const p = Slice(12, paging);
        assert(p.begin == 12 && p.end == 12 && !p.more);
    }

    // ---- the item's stats: type:value pairs, zeros dropped, the item's order kept ----
    {
        std::vector<std::vector<std::string>> const pairs =
            StatPairs({ { 3, 12 }, { 7, 0 }, { 5, -3 }, { 3, 4 } });
        assert(pairs.size() == 3);
        assert(pairs[0][0] == "3" && pairs[0][1] == "12");
        assert(pairs[1][0] == "5" && pairs[1][1] == "-3");
        assert(pairs[2][0] == "3" && pairs[2][1] == "4");   // repeated type: both rows, as the client shows them
    }
    {
        assert(StatPairs({}).empty());
        assert(StatPairs({ { 7, 0 } }).empty());
    }

    // ---- the source word: spawn for the kit's own piece, unknown for every other origin ----
    {
        assert(std::string(SourceWord(true)) == "spawn");
        assert(std::string(SourceWord(false)) == "unknown");
    }
    {
        // The ledger: a recorded slot answers true only for that character, slot, entry and item instance.
        using namespace TortoiseBots::gear::origin;
        KitPieces().clear();
        NoteKitPiece(1001, 0, 1234, 9001);
        NoteKitPiece(1001, 7, 5678, 9002);
        NoteKitPiece(0, 0, 1, 5);            // no character: never recorded
        NoteKitPiece(1002, 0, 0, 6);         // no item: never recorded
        NoteKitPiece(1002, 1, 3, 0);         // no item instance: never recorded
        assert(IsKitPiece(1001, 0, 1234, 9001));
        assert(IsKitPiece(1001, 7, 5678, 9002));
        assert(!IsKitPiece(1001, 0, 1234, 9003));   // same entry, another instance: the piece was replaced
        assert(!IsKitPiece(1001, 0, 5678, 9001));   // same slot and instance id, another entry
        assert(!IsKitPiece(1001, 1, 1234, 9001));   // another slot
        assert(!IsKitPiece(1002, 0, 1234, 9001));   // another character
        assert(!IsKitPiece(1003, 0, 1234, 9001));
        assert(!IsKitPiece(0, 0, 1, 5));
        assert(!IsKitPiece(1002, 1, 3, 0));
    }
    {
        // An unknown tab is an empty value, never a sentinel: the grammar has no `-1`.
        assert(TabWord(0) == "0");
        assert(TabWord(2) == "2");
        assert(TabWord(-1).empty());
    }
    {
        // The kind says which id space `id` came from: the two spaces share the number, so they must not be confused.
        assert(std::string(KindWord(true)) == "talent");
        assert(std::string(KindWord(false)) == "node");
    }
    {
        // A bot with no spec of its own reports the class fallback, and says so instead of passing it off as its pick.
        assert(std::string(SpecSourceWord(true)) == "bot");
        assert(std::string(SpecSourceWord(false)) == "class");
    }

    std::cout << "test_snapshot: OK" << std::endl;
    return 0;
}
