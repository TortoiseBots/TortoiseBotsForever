// The `.bot goto` refund the purse cannot take. Player::ModifyMoney refuses a credit past the money cap and changes nothing then, so
// the exact fee the trip was charged goes by mail instead of being lost. The database work lives here: the command file keeps no
// statements of its own.
#pragma once

#include <cstdint>

class Player;

namespace TortoiseBots
{
namespace player
{
// Mails `copper` to `player` with the returned-goto-fee wording. A connected player gets it in the mailbox list and the new-mail
// notice at once; a page that is out of the world (mid-transfer) is named by guid and reads it at its next login, like any other mail.
void MailGotoRefund(Player* player, std::uint32_t copper);
}
}
