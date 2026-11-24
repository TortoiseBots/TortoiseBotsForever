// The game-free half of the per-order outcome ring (TBF-B2, SPEC-forever-lua-bot-api.md sections 3 and 7): the result word of every
// order the module queued, by the order's own sequence number, for the provider's outcomes(seqs) answer. The B1 transition ring
// (TbOrderRingPure.h) is drained by one reader and carries `verb` too; this one is looked up by seq alone, keeps the LATEST word of
// each order (a long order goes queued -> ok, an interrupt pending:interrupt -> ok) and is bounded in memory like it: at most
// kCapacity orders, the oldest seqs dropped, so a server that never stops ordering cannot grow the ring for good.
//
// No game and no engine header here: TbOrders.cpp pushes at every site that writes the order's result and reads it back through
// h3::OrderOutcome(seq); forever/tools/test_order_outcome_check.cpp drives it directly.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace TortoiseBots
{
namespace h3
{
class OrderOutcomeRing
{
public:
    static constexpr size_t kCapacity = 4096;   // the spec's open-ticket cap per state

    // The order's newest word. A seq already in the ring is updated in place (the ring's order is by seq, not by push time), so a
    // reader that asks twice during one order sees the later word. An empty seq (0) is never stored: a synchronous verb has no
    // sequence, and its verdict is the answer. Past kCapacity the oldest (lowest) seq goes and its ticket ends `lost` engine-side.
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
            _rows.erase(_rows.begin());
    }

    // The order's newest word; false when the ring holds no entry for it (never queued here, or dropped by the cap).
    bool Find(uint32_t seq, std::string& result) const
    {
        auto const it = _rows.find(seq);
        if (it == _rows.end())
            return false;
        result = it->second;
        return true;
    }

    size_t Size() const { return _rows.size(); }
    void Clear() { _rows.clear(); }

private:
    std::map<uint32_t, std::string> _rows;   // ordered by seq: erase(begin()) is the oldest order's word
};
}  // namespace h3
}  // namespace TortoiseBots
