// The `.bot goto` refund the purse cannot take: the module's one place that mails goto money back. The command file calls this and
// keeps no database work of its own.
#include "host/player/TbPlayerGotoRefund.h"

#include "DatabaseEnv.h"
#include "Mail.h"
#include "Player.h"

namespace TortoiseBots
{
namespace player
{
void MailGotoRefund(Player* player, std::uint32_t copper)
{
    if (!player || !copper)
        return;
    // A connected player gets the mail in the mailbox list at once; a page that is out of the world (mid-transfer) is named by guid
    // and reads it at its next login, like any other mail.
    MailReceiver const receiver = player->IsInWorld() ? MailReceiver(player) : MailReceiver(player->GetGUID().GetCounter());
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    MailDraft("Your goto fee", "The destination would not admit you, so your fee is returned by mail.")
        .AddMoney(copper)
        .SendMailTo(trans, receiver, MailSender(MAIL_NORMAL, 0, MAIL_STATIONERY_GM));
    CharacterDatabase.CommitTransaction(trans);
}
}
}
