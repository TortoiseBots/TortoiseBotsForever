// Pure byte tests for the parser BotSession::SendPacket uses for the two native quest-share packets.
#include "forever/src/host/TbQuestShareOfferPure.h"

#include <cassert>
#include <cstdint>

using tbhost::quest::share_packet::Offer;

int main()
{
    std::uint32_t id = 0;

    // SMSG_QUEST_CONFIRM_ACCEPT: uint32 QuestID, then InitiatedBy and title bits.
    std::uint8_t const confirm[] = { 0x34, 0x12, 0x00, 0x00, 0x99, 0x88 };
    assert(tbhost::quest::share_packet::Parse(false, confirm, sizeof(confirm), id) == Offer::PartyConfirm);
    assert(id == 0x1234u);

    // SMSG_QUEST_GIVER_QUEST_DETAILS: packed QuestGiverGUID (empty mask), packed InformUnit (the sharing player),
    // int32 QuestID.
    std::uint8_t const details[] = { 0x00, 0x01, 0x42, 0x78, 0x56, 0x34, 0x12 };
    id = 0;
    assert(tbhost::quest::share_packet::Parse(true, details, sizeof(details), id) == Offer::Manual);
    assert(id == 0x12345678u);

    // A quest giver's own details page has an empty InformUnit: not a share.
    std::uint8_t const giverOnly[] = { 0x00, 0x00, 0x34, 0x12, 0x00, 0x00 };
    assert(tbhost::quest::share_packet::Parse(true, giverOnly, sizeof(giverOnly), id) == Offer::None);

    // Zero and malformed quests are refused, and a truncated packed guid cannot over-read.
    std::uint8_t const zero[] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    assert(tbhost::quest::share_packet::Parse(false, zero, sizeof(zero), id) == Offer::None);
    assert(tbhost::quest::share_packet::Parse(true, details, sizeof(details) - 1, id) == Offer::None);
    assert(tbhost::quest::share_packet::Parse(true, details, 1, id) == Offer::None);
    assert(tbhost::quest::share_packet::Parse(false, confirm, 3, id) == Offer::None);

    return 0;
}
