// The two native quest-share packets a bot session sees, parsed without a core type: BotSession::SendPacket captures
// them before it drops the packet, and a bot test can drive the exact wire bytes through the same parser.
//
// SMSG_QUEST_CONFIRM_ACCEPT          uint32 QuestID, ObjectGuid InitiatedBy, ...
// SMSG_QUEST_GIVER_QUEST_DETAILS     packed QuestGiverGUID, packed InformUnit, int32 QuestID, ...
// InformUnit empty is a quest giver's own details page, not a player's hand share.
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

inline bool ReadU32(std::uint8_t const* data, std::size_t size, std::size_t& pos, std::uint32_t& out)
{
    if (pos + 4 > size)
        return false;
    out = std::uint32_t(data[pos]) | (std::uint32_t(data[pos + 1]) << 8) |
          (std::uint32_t(data[pos + 2]) << 16) | (std::uint32_t(data[pos + 3]) << 24);
    pos += 4;
    return true;
}

// Skips one packed ObjectGuid. `empty` is true for the zero mask (the core writes no bytes for an empty guid).
inline bool SkipPackedGuid(std::uint8_t const* data, std::size_t size, std::size_t& pos, bool& empty)
{
    if (pos >= size)
        return false;
    std::uint8_t const mask = data[pos++];
    empty = mask == 0;
    for (unsigned bit = 0; bit < 8; ++bit)
    {
        if ((mask & (1u << bit)) == 0)
            continue;
        if (pos >= size)
            return false;
        ++pos;
    }
    return true;
}

// `details` selects SMSG_QUEST_GIVER_QUEST_DETAILS; false is SMSG_QUEST_CONFIRM_ACCEPT. Returns None for a packet that
// is not a share (a giver's own details page has an empty InformUnit, and a malformed or zero quest is refused).
inline Offer Parse(bool details, std::uint8_t const* data, std::size_t size, std::uint32_t& questId)
{
    std::size_t pos = 0;
    std::uint32_t id = 0;
    if (!details)
    {
        if (!ReadU32(data, size, pos, id) || id == 0)
            return Offer::None;
        questId = id;
        return Offer::PartyConfirm;
    }

    bool emptyGiver = false;
    if (!SkipPackedGuid(data, size, pos, emptyGiver))
        return Offer::None;
    bool emptyInform = false;
    if (!SkipPackedGuid(data, size, pos, emptyInform) || emptyInform)
        return Offer::None;
    if (!ReadU32(data, size, pos, id) || id == 0 || id > 0x7fffffffu)
        return Offer::None;
    questId = id;
    return Offer::Manual;
}

} // namespace share_packet
} // namespace quest
} // namespace tbhost
