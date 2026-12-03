#pragma once

#include "ObjectGuid.h"
#include "host/TbHostGuildInvitePure.h"

#include <cstdint>
#include <string>
#include <vector>

class GameObject;
class Item;
class Player;

namespace tbhost
{
namespace guild
{

// Founding (blizzlike petition flow).
uint32_t RequiredPetitionSigns();
bool BuyPetition(Player* bot, ObjectGuid const& petitionerNpcGuid, std::string const& guildName, std::string* failReason = nullptr);
bool SignPetition(Player* signer, ObjectGuid const& petitionItemGuid, std::string* failReason = nullptr);
bool TurnInPetition(Player* bot, ObjectGuid const& petitionItemGuid, std::string* failReason = nullptr);

// Guild queries and rank rights.
uint64_t GetGuildId(Player const* player);
ObjectGuid GetLeaderGuid(uint64_t guildId);
bool GetMemberRankId(uint64_t guildId, ObjectGuid const& memberGuid, uint8_t& outRankId);
bool HasAnyRankRight(uint64_t guildId, ObjectGuid const& memberGuid, uint32_t rights);
bool CanEditOfficerNotes(uint64_t guildId, ObjectGuid const& memberGuid);
bool IsMemberOnline(uint64_t guildId, ObjectGuid const& memberGuid);
// What an account-bearing character guid is known to be. A lookup that fails is Unknown, not a player: callers
// that move gold or items must not treat a character neither cache nor login database can name as a customer.
enum class PoolOwnership : uint8_t
{
    Unknown = 0,
    Player,
    Pool
};

// A pool (bot) character by account: the guild leader test that tells a bot-run guild from a player's own (TBF #30).
PoolOwnership ClassifyPoolOwnership(ObjectGuid const& guid);
bool IsPoolCharacter(ObjectGuid const& guid);

// Membership and ranks.
InviteOutcome InviteByName(Player* inviter, std::string const& targetName, std::string* failReason = nullptr);
bool AcceptInvite(Player* invitee, uint64_t guildId, std::string* failReason = nullptr);
bool DeclineInvite(Player* invitee, std::string* failReason = nullptr);
bool SetMemberRank(Player* setter, ObjectGuid const& targetGuid, uint8_t rankOrder, std::string* failReason = nullptr);

// Guild management through the core's own handlers (the owner's `guild <verb>` whispers).
bool LeaveGuild(Player* bot, std::string* failReason = nullptr);
bool PromoteMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason = nullptr);
bool DemoteMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason = nullptr);
bool RemoveMember(Player* actor, ObjectGuid const& targetGuid, std::string* failReason = nullptr);
bool SetLeader(Player* actor, std::string const& targetName, std::string* failReason = nullptr);

// The core's charter price (CONFIG_CHARTER_COST_GUILD) and a line in the bot's guild chat (its rank must allow speech).
uint32_t CharterCost();
bool SayToGuild(Player* bot, std::string const& text, std::string* failReason = nullptr);

// Guild bank: items and money both ways through the core's own handlers.
bool DepositMoney(Player* bot, ObjectGuid const& bankerGuid, uint64_t copper, std::string* failReason = nullptr);
// Returns the copper that actually moved; the core owns the rank right and the
// daily withdrawal limit, so a refusal answers 0 with `failReason` set.
uint32_t WithdrawMoney(Player* bot, ObjectGuid const& bankerGuid, uint64_t copper, std::string* failReason = nullptr);
bool DepositItem(Player* bot, ObjectGuid const& bankerGuid, uint8_t tabId, Item* item, std::string* failReason = nullptr);

// One item stack in the guild bank: which tab and slot hold it and how many.
struct BankItemStack
{
    uint8_t tabId = 0;
    uint8_t slotId = 0;
    uint32_t count = 0;
};

// The stacks of `itemId` across the guild's purchased tabs, in tab/slot order.
// Reads guild_bank_item joined to item_instance; the rank right and daily slot
// limit are not applied here, they are the core's call at withdrawal. World
// thread only: one database read per call, so the planner asks the cached
// count instead.
std::vector<BankItemStack> BankItemStacks(uint64_t guildId, uint32_t itemId);

// How many of `itemId` the guild bank holds, all tabs. Cached per guild for
// kBankCountCacheMs, so the order tick may ask every pass; a withdrawal
// updates the cached total. World thread only.
uint32_t BankItemCount(uint64_t guildId, uint32_t itemId);

// Take up to `count` of `itemId` from the bank stack through the core's own
// withdrawal handler (`HandleSplitGuildBankItemToInventory`), so the rank's
// tab right and its daily slot budget decide. Returns how many reached the
// bot's bags; a refusal answers 0 with `failReason` set. World thread only.
uint32_t WithdrawItem(Player* bot, ObjectGuid const& bankerGuid, uint8_t tabId, uint8_t slotId,
    uint32_t itemId, uint32_t count, std::string* failReason = nullptr);

// The nearest spawned guild bank in the bot's zone within reach.
GameObject* FindGuildBanker(Player* bot, float maxDistYd);

// Mail SEND (through HandleSendMail; postage and delivery delay are the core's).
bool SendMail(Player* sender, ObjectGuid const& mailboxGuid, std::string const& targetName,
    std::string const& subject, std::string const& body, uint64_t copper,
    std::vector<ObjectGuid> const& attachmentGuids, std::string* failReason = nullptr);

// Mail SEND that reaches the receiver at once: the item hand-over runs
// through MailDraft with no delivery delay instead of the client packet,
// whose one-hour item delay would hold a finished order in the receiver's
// mailbox. Postage is not charged and the mailbox is not validated: the
// caller owns reachability.
bool SendMailNow(Player* sender, std::string const& targetName, std::string const& subject,
    std::string const& body, std::vector<ObjectGuid> const& attachmentGuids,
    std::string* failReason = nullptr);

} // namespace guild
} // namespace tbhost
