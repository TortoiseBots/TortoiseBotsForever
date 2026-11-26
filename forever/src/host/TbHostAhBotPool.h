#pragma once

// The seller's item pool on ForeverCore: the same TB candidate rules (runtime/policy/ah/AhBotItemPoolPolicy.h)
// fed from this core's item templates and world data. Built once, lazily, on the world thread; rebuilt by
// `.tb ahbot reload`. The pool holds item ids only, so a reload costs no more than the one scan.

#include "runtime/policy/ah/AhBotItemPoolPolicy.h"

#include <cstdint>
#include <string>

namespace tbhost
{
namespace ahbot
{

class ItemPool
{
public:
    static ItemPool& Instance();

    // World thread only: scans the item templates and the world tables once.
    void Load();
    void MarkStale() { m_loaded = false; }

    bool IsLoaded() const { return m_loaded; }
    std::uint32_t PickItem() const;
    std::size_t CandidateCount() const { return m_table.CandidateCount(); }
    std::string Status() const;

private:
    ItemPool() = default;

    ai::AhBotItemPoolTable m_table;
    bool m_loaded = false;
};

} // namespace ahbot
} // namespace tbhost
