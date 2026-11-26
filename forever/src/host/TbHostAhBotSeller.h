#pragma once

// The offline seller's own account and characters (TBF #304, ported from TB runtime/AhBotSellerAccount.cpp).
// The account is created once, with a random password that is never stored or logged; the characters never log
// in and exist only to own the listings (a seller name a customer can see, and a mailbox the core can deliver
// to). The registry table `tortoise_bots_ahbot_seller` names them for repairs and the observability daemon, and
// a server whose characters user may not create it still works from the account's own character rows.
//
// World thread only: the account row is read through AccountMgr, characters through the characters database,
// and new characters are made with BotMgr::CreateCharacter (which queues the saves). Nothing here runs on a map
// or packet thread.

#include "ObjectGuid.h"

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace tbhost
{
namespace ahbot
{

class Seller
{
public:
    static Seller& Instance();

    // One world tick: creates the account, then its characters, then checks them about every
    // AiPlayerbot.AhBot.SellerRepairIntervalSeconds. Cheap when healthy.
    void Update(std::uint32_t diff);

    // The account exists and both factions have a character that owns a house.
    bool Ready() const;
    std::uint32_t AccountId() const { return m_accountId; }

    bool IsSeller(ObjectGuid const& guid) const;
    std::vector<std::uint32_t> Guids() const;

    // One of this house's faction (the neutral house takes either); empty when that faction has no character.
    ObjectGuid PickGuid(std::uint32_t houseId) const;

    // Deletes up to `maxMails` of the sellers' mails with their attachments, as TB does: the seller never reads them.
    std::uint32_t PurgeMail(std::uint32_t maxMails);

    // Characters that disappeared since the last call; their listings must go too.
    std::vector<std::uint32_t> TakeRetired();
    bool HasRetired() const { return !m_retired.empty(); }

    std::string Status() const;

    // Forget the cached characters and read them again on the next tick (`.tb ahbot reload`).
    void MarkStale();

private:
    Seller() = default;

    struct PendingCreate
    {
        std::string name;
        std::uint64_t atMs = 0;
    };

    void EnsureAccount();
    bool RefreshCharacters();
    bool CreateCharacter(bool alliance, std::string& name);
    void EnsureRegistry();
    void LogOnce(std::string const& key, std::string const& line);

    bool m_registryChecked = false;
    bool m_registry = false;
    bool m_invalidNameLogged = false;

    std::uint32_t m_accountId = 0;
    std::string m_accountName;
    std::uint32_t m_retryMs = 0;
    std::uint32_t m_refreshMs = 0;
    std::uint64_t m_nowMs = 0;

    std::vector<std::uint32_t> m_alliance;
    std::vector<std::uint32_t> m_horde;
    std::unordered_set<std::uint32_t> m_guids;
    std::vector<std::uint32_t> m_retired;

    std::vector<PendingCreate> m_creatingAlliance;
    std::vector<PendingCreate> m_creatingHorde;
    bool m_forceRefresh = false;

    std::unordered_set<std::string> m_loggedOnce;
};

} // namespace ahbot
} // namespace tbhost
