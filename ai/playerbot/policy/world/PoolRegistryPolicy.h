// The pool registry's decisions (world slice W0, fix round of round W0-A of FOREVER-W0-W4-SPEC.md): is a registry row
// still about the account the module created, and what does a creation that stopped halfway need?
//
// The registry rows live in the characters database (forever/src/host/pool/TbPoolRegistry.cpp). A row is not ownership by
// itself: a characters-database restore, a manual repair or an auth id that was deleted and reused can leave a row naming
// an id that now belongs to somebody else's account. A row is trusted only when all of these hold:
//   - the account id still resolves to a name (AccountMgr::GetName),
//   - that name is the row's username, with the pool's naming prefix (`TBPOOL<nnnn>`),
//   - the name still resolves back to that id (AccountMgr::GetId: the name was not reused by a newer account),
//   - the account carries the row's creation stamp. The stamp is the random token written as the account's e-mail when the
//     module creates it (AccountMgr::CreateAccount takes one and AccountMgr::GetEmail reads it back; CreateAccount keeps no
//     other field the module may read), so an id reused by a real account - even one renamed to a pool name - does not match.
// Anything else is stale: the module marks the row and never acts on that account or its characters.
//
// Pure (std only): ai/playerbot/policy/world/PoolRegistryPolicy.h is the module's own decision code, tested by
// forever/tools/test_pool_registry_policy.cpp and used by the registry and the creation below.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace world
{

// TortoiseBots.Pool.MaxCharacters, the hard ceiling on the pool's characters (ready or being created). A request beyond it
// is refused; the per-command count only bounds one job, not the table.
inline constexpr std::uint32_t DefaultMaxPoolCharacters = 50;

// A registry row's state. `creating` is written before the irreversible step; only `ready` rows are used.
enum class PoolRowState : std::uint8_t
{
    Creating,
    Ready,
    Stale,
};

inline char const* PoolRowStateText(PoolRowState state)
{
    switch (state)
    {
        case PoolRowState::Ready: return "ready";
        case PoolRowState::Stale: return "stale";
        case PoolRowState::Creating: break;
    }
    return "creating";
}

// An unknown text is never read as ready: it keeps the row out of use (do less).
inline PoolRowState PoolRowStateFromText(std::string const& text)
{
    if (text == "ready")
        return PoolRowState::Ready;
    if (text == "stale")
        return PoolRowState::Stale;
    return PoolRowState::Creating;
}

// The core uppercases account names and e-mails on creation (Utf8ToUpperOnlyLatin, AccountMgr.cpp); a row stores what the
// module wrote, so both sides are compared in that form.
inline std::string NormalizePoolAccountName(std::string name)
{
    for (char& c : name)
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
    return name;
}

// `TBPOOL<nnnn>`, the pool's account name for a number (four digits, so it stays inside the core's 16-character name and
// reads back as a pool name).
inline std::string PoolAccountName(std::uint32_t number)
{
    std::string digits = std::to_string(number);
    if (digits.size() < 4)
        digits.insert(digits.begin(), 4 - digits.size(), '0');
    return "TBPOOL" + digits;
}

// The pool's own naming prefix: `TBPOOL` and exactly four digits.
inline bool IsPoolAccountName(std::string const& name)
{
    std::string const upper = NormalizePoolAccountName(name);
    if (upper.size() != 10 || upper.compare(0, 6, "TBPOOL") != 0)
        return false;
    for (std::size_t i = 6; i < upper.size(); ++i)
        if (upper[i] < '0' || upper[i] > '9')
            return false;
    return true;
}

// The creation stamp as the module writes it: sixteen uppercase hex digits.
inline bool IsPoolStamp(std::string const& stamp)
{
    if (stamp.size() != 16)
        return false;
    for (char const c : stamp)
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
            return false;
    return true;
}

struct PoolAccountClaim
{
    std::uint32_t accountId = 0;
    std::string username;
    std::string stamp;
};

struct PoolAccountFacts
{
    bool found = false;           // AccountMgr::GetName answered a non-empty name for the id
    std::string name;             // that name
    std::uint32_t idOfName = 0;   // AccountMgr::GetId(the row's username)
    std::string email;            // AccountMgr::GetEmail(the id)
};

enum class PoolAccountCheck : std::uint8_t
{
    Trusted,
    NoAccount,        // the id (or the row's) does not resolve: nothing there to act on
    NameOutsidePool,  // the row's username is not a pool name: not ours by construction
    NameChanged,      // the id now answers a different name: deleted and reused, or renamed
    NameReused,       // the username now belongs to a different id: deleted and re-created
    StampMissing,     // the row has no stamp (a row from before the stamp existed, or a broken one)
    StampChanged,     // the account's stamp is not the row's: somebody else's account
};

inline PoolAccountCheck CheckPoolAccount(PoolAccountClaim const& claim, PoolAccountFacts const& facts)
{
    if (!claim.accountId || !facts.found || facts.name.empty())
        return PoolAccountCheck::NoAccount;
    if (!IsPoolAccountName(claim.username))
        return PoolAccountCheck::NameOutsidePool;
    if (NormalizePoolAccountName(facts.name) != NormalizePoolAccountName(claim.username))
        return PoolAccountCheck::NameChanged;
    if (facts.idOfName != claim.accountId)
        return PoolAccountCheck::NameReused;
    if (claim.stamp.empty())
        return PoolAccountCheck::StampMissing;
    if (NormalizePoolAccountName(facts.email) != NormalizePoolAccountName(claim.stamp))
        return PoolAccountCheck::StampChanged;
    return PoolAccountCheck::Trusted;
}

inline char const* PoolAccountCheckText(PoolAccountCheck check)
{
    switch (check)
    {
        case PoolAccountCheck::Trusted: return "its account is the pool's";
        case PoolAccountCheck::NoAccount: return "its account is not in the auth database";
        case PoolAccountCheck::NameOutsidePool: return "its username does not carry the pool prefix";
        case PoolAccountCheck::NameChanged: return "its account id now names another account";
        case PoolAccountCheck::NameReused: return "its username now belongs to another account id";
        case PoolAccountCheck::StampMissing: return "it carries no creation stamp";
        case PoolAccountCheck::StampChanged: return "its account does not carry its creation stamp";
    }
    return "it is not the pool's";
}

// A creation row that stopped halfway (state `creating`). These are the facts the reconciliation has: the account's
// identity, and whether the character the row names is in the character cache, on that account.
enum class PoolCharacterAction : std::uint8_t
{
    Finish,     // the core has the character on the account: stamp the row ready
    DropRow,    // the character was never made: drop the pool's row only
    MarkStale,  // the name belongs to somebody else, or the account is not the pool's: never touch it
};

inline PoolCharacterAction DecidePoolCharacter(PoolAccountCheck account, bool characterFound, bool characterOnAccount)
{
    if (account != PoolAccountCheck::Trusted)
        return characterFound ? PoolCharacterAction::MarkStale : PoolCharacterAction::DropRow;
    if (!characterFound)
        return PoolCharacterAction::DropRow;
    return characterOnAccount ? PoolCharacterAction::Finish : PoolCharacterAction::MarkStale;
}

enum class PoolAccountAction : std::uint8_t
{
    Finish,          // a character of it is ready: the account row becomes ready
    RemoveAccount,   // a verified pool account whose character was never made: delete it and its rows
    DropRow,         // nothing was created: drop the pool's row only
    MarkStale,       // not the pool's account: mark the row and never touch the account
};

inline PoolAccountAction DecidePoolAccount(PoolAccountCheck account, bool hasReadyCharacter)
{
    if (account == PoolAccountCheck::NoAccount)
        return PoolAccountAction::DropRow;
    if (account != PoolAccountCheck::Trusted)
        return PoolAccountAction::MarkStale;
    return hasReadyCharacter ? PoolAccountAction::Finish : PoolAccountAction::RemoveAccount;
}

// One creation request against the total ceiling: what may be made, not what was asked. 0 means refuse (the request would
// add nothing, and the caller says why).
inline std::uint32_t AllowedPoolCharacters(std::uint32_t requested, std::uint32_t present, std::uint32_t cap)
{
    if (present >= cap)
        return 0;
    return std::min(requested, cap - present);
}

inline bool PoolHasRoomForCharacter(std::uint32_t charactersOnAccount, std::uint32_t perAccount)
{
    return charactersOnAccount < perAccount;
}

} // namespace world
} // namespace TortoiseBots
