// `.tb snapshot` (#323): the rules of the read-only bot snapshot, core-free so a unit test can prove them
// (forever/tools/test_snapshot.cpp). The handler is host/TbSnapshot.cpp; here live the paging words, the page a call
// shows, the item-stat list and the source word.
//
// The reply (forever/docs/TB-COMMANDS.md, section 25) is `snapshot-begin`, then per bot one `bot` header, one `talent`
// row per spent talent and one `item` row per worn slot, then `snapshot-end`. A party answers at most `limit` bots a
// call (default 5, up to 10), one page at a time, and at most kMaxReplyRows records a reply.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace snap
{
// A party snapshot is bounded per call: five bots unless `limit=` asks otherwise, and never more than ten. `page=`
// counts from 1.
constexpr std::uint32_t kDefaultLimit = 5;
constexpr std::uint32_t kMaxLimit = 10;
constexpr std::uint32_t kMaxPage = 1000;

// `limit=` bounds the bots of a page, not the records a bot's trait config can produce: a malformed, duplicated or
// future-expanded config would otherwise make one reply unbounded. A reply shows at most this many records in all — the
// bot headers, the talent rows and the item rows — and stops adding bots when no record slot remains; every record it
// left out is counted on the end line (`omitted=`, and `trunc=yes`). Ten bots of the largest builds hold 640 records (a
// header, at most 44 distinct talents and 19 worn slots each), so the budget leaves headroom above that.
constexpr std::uint32_t kMaxReplyRows = 700;

struct Paging
{
    std::uint32_t limit = kDefaultLimit;
    std::uint32_t page = 1;
};

// The words after the address: `limit=<1-10>` and `page=<1-1000>`, each at most once. False = a word that is neither,
// is repeated or is out of range; `code`/`detail` say which.
bool ParsePaging(std::vector<std::string> const& words, std::size_t pos, Paging& out, std::string& code,
    std::string& detail);

// The half-open range of addressed bots this page shows, and whether another page follows.
struct Page
{
    std::size_t begin = 0;
    std::size_t end = 0;
    bool more = false;
};
Page Slice(std::size_t count, Paging const& paging);

// What one bot adds to a reply with `remaining` record slots left: its header, then its talent rows, then its item rows,
// in the order the reply writes them. A bot with no slot left shows nothing and counts as omitted, header included, so
// the budget bounds every record kind. The header's `talents=`/`items=` count only the rows that follow it.
struct BotRows
{
    bool shown = false;
    std::size_t talents = 0;
    std::size_t items = 0;
    std::size_t omitted = 0;
};
BotRows FitBot(std::size_t talentCount, std::size_t itemCount, std::size_t remaining);

// The item's stats in the grammar's list-of-pairs form (`type:value;type:value`), zero values dropped, the item's own
// order kept. A type repeated on one item keeps every row, as the client shows them.
std::vector<std::vector<std::string>> StatPairs(std::vector<std::pair<std::uint32_t, std::int32_t>> const& stats);

// Where a worn item came from, as far as the module knows: `spawn` for a piece the generated spawn kit put in that
// slot, `unknown` for everything else (loot, vendor, a player's gift and gear from an earlier session are not tracked).
char const* SourceWord(bool fromSpawnKit);

// The class tab a talent row shows: 0-2, and empty (an empty value, never a sentinel like -1) for a node outside the
// three trees.
std::string TabWord(std::int32_t tab);

// What a talent row's `id` names: a Talent.db2 id (`talent`), or the trait node id of a talent that table has no row for
// (`node`). The two id spaces are separate and can collide, so the row never leaves the reader to guess.
char const* KindWord(bool fromTalentTable);

// Where a bot header's `spec` came from: the bot's own pick (`bot`), or the class's fallback spec (`class`) when it has
// none of its own.
char const* SpecSourceWord(bool ownPick);

// ---- definitions ----

inline bool ParseWordNumber(std::string_view text, std::uint32_t min, std::uint32_t max, std::uint32_t& out)
{
    if (text.empty() || text.size() > 5)
        return false;
    std::uint32_t value = 0;
    for (char c : text)
    {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + std::uint32_t(c - '0');
    }
    if (value < min || value > max)
        return false;
    out = value;
    return true;
}

inline bool ParsePaging(std::vector<std::string> const& words, std::size_t pos, Paging& out, std::string& code,
    std::string& detail)
{
    bool seenLimit = false, seenPage = false;
    for (std::size_t i = pos; i < words.size(); ++i)
    {
        std::string const& word = words[i];
        bool const isLimit = word.compare(0, 6, "limit=") == 0;
        bool const isPage = word.compare(0, 5, "page=") == 0;
        if (!isLimit && !isPage)
        {
            code = "unexpected-argument";
            detail = word;
            return false;
        }
        bool const& seen = isLimit ? seenLimit : seenPage;
        if (seen)
        {
            code = "bad-argument";
            detail = word + " is given twice";
            return false;
        }
        std::uint32_t value = 0;
        bool const ok = isLimit ? ParseWordNumber(std::string_view(word).substr(6), 1, kMaxLimit, value)
                                : ParseWordNumber(std::string_view(word).substr(5), 1, kMaxPage, value);
        if (!ok)
        {
            code = "bad-argument";
            detail = word;
            return false;
        }
        (isLimit ? seenLimit : seenPage) = true;
        (isLimit ? out.limit : out.page) = value;
    }
    return true;
}

inline Page Slice(std::size_t count, Paging const& paging)
{
    Page page;
    std::size_t const start = std::size_t(paging.page - 1) * paging.limit;
    page.begin = start < count ? start : count;
    page.end = std::min(count, page.begin + paging.limit);
    page.more = page.end < count;
    return page;
}

inline BotRows FitBot(std::size_t talentCount, std::size_t itemCount, std::size_t remaining)
{
    BotRows rows;
    if (remaining == 0)
    {
        rows.omitted = 1 + talentCount + itemCount;
        return rows;
    }
    rows.shown = true;
    --remaining;
    rows.talents = std::min(talentCount, remaining);
    remaining -= rows.talents;
    rows.items = std::min(itemCount, remaining);
    rows.omitted = (talentCount - rows.talents) + (itemCount - rows.items);
    return rows;
}

inline std::vector<std::vector<std::string>> StatPairs(std::vector<std::pair<std::uint32_t, std::int32_t>> const& stats)
{
    std::vector<std::vector<std::string>> out;
    for (auto const& [type, value] : stats)
        if (value != 0)
            out.push_back({ std::to_string(type), std::to_string(value) });
    return out;
}

inline char const* SourceWord(bool fromSpawnKit)
{
    return fromSpawnKit ? "spawn" : "unknown";
}

inline std::string TabWord(std::int32_t tab)
{
    return tab < 0 ? std::string() : std::to_string(tab);
}

inline char const* KindWord(bool fromTalentTable)
{
    return fromTalentTable ? "talent" : "node";
}

inline char const* SpecSourceWord(bool ownPick)
{
    return ownPick ? "bot" : "class";
}
} // namespace snap
} // namespace TortoiseBots
