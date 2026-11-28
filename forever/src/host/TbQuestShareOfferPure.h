// The two native quest-share packets a bot session sees, parsed without a core type: BotSession::SendPacket captures
// them before it drops the packet, and a bot test drives the exact wire bytes through the same parser.
//
// SMSG_QUEST_CONFIRM_ACCEPT          uint32 QuestID, ObjectGuid InitiatedBy (the sharer), ...      (QuestPackets.cpp:646)
// SMSG_QUEST_GIVER_QUEST_DETAILS     ObjectGuid QuestGiverGUID, ObjectGuid InformUnit (the sharer), int32 QuestID, ...
// InformUnit empty is a quest giver's own details page, not a player's hand share.
//
// An ObjectGuid on the wire is ForeverCore's packed form (pinned core 7509ecbf, ObjectGuid.cpp operator<< / operator>>):
// a little-endian uint16 mask, bit i set when guid byte i (of 16: _data[0] = low, then _data[1] = high, each little
// endian) is not zero, then those bytes in order - up to 16. The reader treats a guid whose bit 15 (the top byte, which
// holds the type) is clear as empty, after consuming its bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace tbhost
{
namespace quest
{
namespace share_packet
{

enum class Offer : std::uint8_t
{
    None,
    PartyConfirm,
    Manual
};

struct PackedGuid
{
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    bool empty = true;
};

inline bool ReadU32(std::uint8_t const* data, std::size_t size, std::size_t& pos, std::uint32_t& out)
{
    if (pos + 4 > size)
        return false;
    out = std::uint32_t(data[pos]) | (std::uint32_t(data[pos + 1]) << 8) |
          (std::uint32_t(data[pos + 2]) << 16) | (std::uint32_t(data[pos + 3]) << 24);
    pos += 4;
    return true;
}

// One packed ObjectGuid, exactly as the core's operator>> reads it. False only when the bytes run out.
inline bool ReadPackedGuid(std::uint8_t const* data, std::size_t size, std::size_t& pos, PackedGuid& out)
{
    out = PackedGuid();
    if (pos + 2 > size)
        return false;
    std::uint16_t const mask = std::uint16_t(data[pos] | (std::uint16_t(data[pos + 1]) << 8));
    pos += 2;
    std::uint8_t bytes[16] = {};
    for (unsigned i = 0; i < 16; ++i)
    {
        if ((mask & (1u << i)) == 0)
            continue;
        if (pos >= size)
            return false;
        bytes[i] = data[pos++];
    }
    if ((mask & 0x8000u) == 0)
        return true;   // the core's "empty": bytes consumed, value cleared
    for (unsigned i = 0; i < 8; ++i)
    {
        out.low |= std::uint64_t(bytes[i]) << (8 * i);
        out.high |= std::uint64_t(bytes[8 + i]) << (8 * i);
    }
    out.empty = out.low == 0 && out.high == 0;
    return true;
}

struct ParsedOffer
{
    Offer kind = Offer::None;
    bool malformed = false;     // the bytes do not hold the layout (a share packet that cannot be read)
    std::uint32_t questId = 0;
    PackedGuid sharer;
};

// `details` selects SMSG_QUEST_GIVER_QUEST_DETAILS; false is SMSG_QUEST_CONFIRM_ACCEPT. Kind None for a packet that is
// not a share: a giver's own details page (empty InformUnit) is well formed, a truncated one or a zero quest is not.
inline ParsedOffer Parse(bool details, std::uint8_t const* data, std::size_t size)
{
    ParsedOffer out;
    std::size_t pos = 0;
    std::uint32_t id = 0;
    if (!details)
    {
        if (!ReadU32(data, size, pos, id) || id == 0 || !ReadPackedGuid(data, size, pos, out.sharer) || out.sharer.empty)
        {
            out.malformed = true;
            return out;
        }
        out.kind = Offer::PartyConfirm;
        out.questId = id;
        return out;
    }

    PackedGuid giver;
    if (!ReadPackedGuid(data, size, pos, giver) || !ReadPackedGuid(data, size, pos, out.sharer))
    {
        out.malformed = true;
        return out;
    }
    if (out.sharer.empty)
        return out;   // a giver's own details page: not a share, nothing about a pending share changes
    if (!ReadU32(data, size, pos, id) || id == 0 || id > 0x7fffffffu)
    {
        out.malformed = true;
        return out;
    }
    out.kind = Offer::Manual;
    out.questId = id;
    return out;
}

// The offer a session keeps: the last share packet's kind, quest and sharer.
struct Captured
{
    Offer kind = Offer::None;
    std::uint32_t questId = 0;
    std::uint64_t sharerLow = 0;
    std::uint64_t sharerHigh = 0;
};

// After one share-opcode packet: a share replaces the record; a share packet that cannot be read clears it (so a later
// share of the same quest can never inherit an older, stale kind); a giver's own details page leaves it.
inline Captured AfterPacket(Captured const& before, ParsedOffer const& parsed)
{
    if (parsed.kind != Offer::None)
        return Captured{ parsed.kind, parsed.questId, parsed.sharer.low, parsed.sharer.high };
    if (parsed.malformed)
        return Captured();
    return before;
}

// The kind for the core's pending share (Player::GetSharedQuestID / GetPlayerSharingQuest): only a record of that quest
// AND that sharer counts. The caller clears the record whatever the answer (it is consumed).
inline Offer Match(Captured const& c, std::uint32_t questId, std::uint64_t sharerLow, std::uint64_t sharerHigh)
{
    if (c.kind == Offer::None || c.questId != questId || c.sharerLow != sharerLow || c.sharerHigh != sharerHigh)
        return Offer::None;
    return c.kind;
}

} // namespace share_packet
} // namespace quest
} // namespace tbhost
