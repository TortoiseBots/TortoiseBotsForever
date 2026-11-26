// The game-free half of the per-order outcome ring (TBF-B2, SPEC-forever-lua-bot-api.md sections 3 and 7): the result word of every
// order the module queued, by the order's own sequence number, for the provider's outcomes(seqs) answer. The B1 transition ring
// (TbOrderRingPure.h) is drained by one reader and carries `verb` too; this one is looked up by seq alone, keeps the LATEST word of
// each order (a long order goes queued -> ok, an interrupt pending:interrupt -> ok) and is bounded in memory like it: at most
// kCapacity orders, the oldest seqs dropped, so a server that never stops ordering cannot grow the ring for good. A dropped order's
// ticket still ends at once: its seq is remembered (up to kEvictedCapacity) and answers `fail:evicted`, never a silent engine timeout.
//
// No game and no engine header here: TbOrders.cpp pushes at every site that writes the order's result and reads it back through
// h3::OrderOutcome(seq); forever/tools/test_order_outcome_check.cpp drives it directly.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace TortoiseBots
{
namespace h3
{
class OrderOutcomeRing
{
public:
    static constexpr size_t kCapacity = 4096;         // the spec's open-ticket cap per state: the words kept
    static constexpr size_t kEvictedCapacity = 4096;  // the dropped seqs remembered, so each ticket ends `fail:evicted`
    static constexpr char const* kEvictedResult = "fail:evicted";

    // The order's newest word. A seq already in the ring is updated in place (the ring's order is by seq, not by push time), so a
    // reader that asks twice during one order sees the later word. An empty seq (0) is never stored: a synchronous verb has no
    // sequence, and its verdict is the answer. Past kCapacity the oldest (lowest) seq goes and is remembered as evicted.
    void Push(uint32_t seq, std::string result)
    {
        if (seq == 0)
            return;
        auto const it = _rows.find(seq);
        if (it != _rows.end())
        {
            it->second = std::move(result);
            return;
        }
        _rows.emplace(seq, std::move(result));
        if (_rows.size() > kCapacity)
        {
            _evicted.insert(_rows.begin()->first);
            _rows.erase(_rows.begin());
            if (_evicted.size() > kEvictedCapacity)
                _evicted.erase(_evicted.begin());
        }
    }

    // The order's newest word; false when the ring never held it. A seq the cap dropped answers its one terminal word instead, so a
    // ticket's reader ends it now rather than at the engine's timeout.
    bool Find(uint32_t seq, std::string& result) const
    {
        auto const it = _rows.find(seq);
        if (it != _rows.end())
        {
            result = it->second;
            return true;
        }
        if (_evicted.count(seq))
        {
            result = kEvictedResult;
            return true;
        }
        return false;
    }

    size_t Size() const { return _rows.size(); }
    size_t Evicted() const { return _evicted.size(); }
    void Clear()
    {
        _rows.clear();
        _evicted.clear();
    }

private:
    std::map<uint32_t, std::string> _rows;   // ordered by seq: erase(begin()) is the oldest order's word
    std::set<uint32_t> _evicted;             // the seqs whose word the cap dropped: they end `fail:evicted`
};
}  // namespace h3
}  // namespace TortoiseBots
