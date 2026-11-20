// W0 (FOREVER-W0-W4-SPEC.md, round W0-A, fix round): creation of the pool's characters, see TbPoolCreate.h. Everything runs on the
// world thread: the schema guard, the registry writes and the core's own character creation. One character per tick at most, paced
// by TortoiseBots.Pool.CreatePerMinute, so `.tb pool create 200` is a job of about seven minutes and never a burst.
//
// The protocol is write-ahead: the claim row goes in first, the irreversible step second, the row's `ready` third. Every step is
// idempotent - an account is adopted when its name and e-mail carry the claim's stamp, a character is adopted when the cache has
// the claim's name on the claim's account - so a crash, a failed write or a restart never leaves an unmanaged account or
// character, and reconciliation only ever removes what the claim proves the pool made.
#include "host/pool/TbPoolCreate.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <string>

#ifdef TORTOISEBOTS_SLICE1

#include "host/pool/TbPoolRegistry.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/world/PoolCompositionPolicy.h"
#include "ai/playerbot/policy/world/PoolRegistryPolicy.h"
#include "compat/TbCompat_WL0.h"

#include "AccountMgr.h"
#include "CharacterCache.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "ObjectGuid.h"
#include "Random.h"
#include "StringFormat.h"
#include "runtime/BotNameService.h"

namespace TortoiseBots
{
namespace pool
{
namespace
{
// Long enough for the core's own rules (MAX_PASS_STR, AccountMgr.cpp), and the alphabet leaves out the characters that are hard to
// tell apart. The password is only ever handed to `AccountMgr::CreateAccount`.
constexpr std::size_t kPasswordLength = 16;
char const* const kPasswordAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789";
char const* const kStampAlphabet = "0123456789ABCDEF";

// 9999 accounts is far beyond any pool the spec asks for, and keeps `TBPOOL<nnnn>` inside the core's 16-character account name.
constexpr std::uint32_t kHighestAccount = 9999;

// How many names one tick may skip when the auth database already has an account of them (somebody else's, never touched).
constexpr std::uint32_t kAccountNameTries = 64;

enum class Step
{
    Made,
    Retry,      // this tick's candidate was not usable; the request is not consumed
    Failed,     // the job stops, the reason is in State::stop
};

struct State
{
    std::uint32_t remaining = 0;
    std::uint32_t created = 0;
    std::uint32_t skipped = 0;
    std::uint32_t intervalMs = 2000;
    std::uint32_t nextMs = 0;
    std::uint32_t serial = 0;                  // the composition sequence: the pool's character count, continued across restarts
    std::uint32_t nextAccount = 0;             // 0 = one past the highest registered number
    std::uint32_t nameTries = 0;
    std::uint32_t poolCharacters = 0;          // ready + claimed characters when the job started, then +1 per character it makes
    std::string stop;
};

State& Get()
{
    static State state;
    return state;
}

void Finish(State& s, std::string const& why)
{
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool create stopped after {} character(s) ({} already-existing name(s) skipped): {}", s.created, s.skipped, why);
    s.remaining = 0;
    if (s.stop.empty())
        s.stop = why;
}

std::string RandomPassword()
{
    std::string password;
    password.reserve(kPasswordLength);
    std::size_t const alphabet = std::char_traits<char>::length(kPasswordAlphabet);
    for (std::size_t i = 0; i < kPasswordLength; ++i)
        password.push_back(kPasswordAlphabet[urand(0, std::uint32_t(alphabet - 1))]);
    return password;
}

// The creation stamp: sixteen uppercase hex digits, written as the account's e-mail so `AccountMgr::GetEmail` can read it back
// (CreateAccount uppercases it; this is already uppercase).
std::string RandomStamp()
{
    std::string stamp;
    stamp.reserve(16);
    for (int i = 0; i < 16; i += 4)
    {
        std::uint32_t const value = urand(0, 0xffff);
        for (int shift = 12; shift >= 0; shift -= 4)
            stamp.push_back(kStampAlphabet[(value >> shift) & 0xf]);
    }
    return stamp;
}

// `TBPOOL<number>`, and the number after it for the next attempt.
std::string AccountNameFor(std::uint32_t& number)
{
    if (!number)
    {
        std::string const next = NextAccountName();        // TBPOOL0001 when the registry is empty
        number = std::uint32_t(std::strtoul(next.c_str() + 6, nullptr, 10));
    }
    return world::PoolAccountName(number);
}

struct ChosenAccount
{
    std::uint32_t id = 0;
    std::string username;
};

bool AccountCarriesStamp(std::uint32_t accountId, std::string const& username, std::string const& stamp)
{
    if (!accountId)
        return false;
    std::string name;
    if (!AccountMgr::GetName(accountId, name) || world::NormalizePoolAccountName(name) != world::NormalizePoolAccountName(username))
        return false;
    std::string email;
    return AccountMgr::GetEmail(accountId, email) && world::NormalizePoolAccountName(email) == world::NormalizePoolAccountName(stamp);
}

// The account this character goes on: one of the registry's with room, else a claim and `AccountMgr::CreateAccount`. Empty `id`
// means Step::Retry or Step::Failed, which `why` then explains.
ChosenAccount AccountFor(State& s, Step& step)
{
    if (std::uint32_t const room = AccountWithRoom())
    {
        for (Account const& account : Accounts())
            if (account.id == room)
                return ChosenAccount{ account.id, account.username };
    }
    for (std::uint32_t attempt = 0; attempt < kAccountNameTries; ++attempt)
    {
        if (s.nextAccount > kHighestAccount)
        {
            step = Step::Failed;
            s.stop = "the pool's account range TBPOOL0001-9999 is used up";
            return {};
        }
        std::uint32_t number = s.nextAccount;
        std::string const username = AccountNameFor(number);
        s.nextAccount = number + 1;

        // The claim first: from here on a crash leaves a row the reconciliation can finish or remove.
        Account claim;
        claim.username = username;
        claim.stamp = RandomStamp();
        claim.state = world::PoolRowState::Creating;
        claim.created = std::int64_t(std::time(nullptr));
        if (!StoreAccount(claim))
        {
            step = Step::Failed;
            s.stop = "the pool account row " + username + " could not be written";
            return {};
        }

        std::string password = RandomPassword();
        AccountOpResult const result = sAccountMgr->CreateAccount(username, password, claim.stamp);
        std::fill(password.begin(), password.end(), '\0');       // the random password is not kept, logged or stored

        if (result == AccountOpResult::AOR_OK)
        {
            std::uint32_t const accountId = AccountMgr::GetId(username);
            if (!accountId)
            {
                // The claim (state creating, no id) stays: the reconciliation resolves the name and its stamp at the next start.
                step = Step::Failed;
                s.stop = "the account " + username + " was created but its id cannot be read";
                return {};
            }
            claim.id = accountId;
            if (!UpdateAccount(claim))
            {
                step = Step::Failed;
                s.stop = "the account " + username + " was created but not registered (see the error line)";
                return {};
            }
            TC_LOG_INFO("tortoisebots", "TortoiseBots: pool account {} (#{}) created", username, accountId);
            return ChosenAccount{ accountId, username };
        }

        // Not OK. The account may still be ours (a write that landed but answered an error, or a retry after a crash): the
        // claim's stamp says so, and only that is adopted. Any other account of that name is somebody else's and is left alone.
        if (result == AccountOpResult::AOR_DB_INTERNAL_ERROR || result == AccountOpResult::AOR_NAME_ALREADY_EXIST)
        {
            std::uint32_t const accountId = AccountMgr::GetId(username);
            if (AccountCarriesStamp(accountId, username, claim.stamp))
            {
                claim.id = accountId;
                if (!UpdateAccount(claim))
                {
                    step = Step::Failed;
                    s.stop = "the account " + username + " was created but not registered (see the error line)";
                    return {};
                }
                TC_LOG_INFO("tortoisebots", "TortoiseBots: pool account {} (#{}) adopted (its creation had already landed)", username, accountId);
                return ChosenAccount{ accountId, username };
            }
        }

        // Nothing of the pool's exists under this name: drop the claim only, never the account.
        DeleteAccountRow(username);
        if (result == AccountOpResult::AOR_NAME_ALREADY_EXIST)
        {
            ++s.skipped;
            TC_LOG_INFO("tortoisebots", "TortoiseBots: pool account {} already exists outside the pool registry: skipped", username);
            step = Step::Retry;
            continue;
        }

        // U4 of the spec: a core that cannot create an account (no Battle.net account, say) stops creation with the result code.
        step = Step::Failed;
        s.stop = Trinity::StringFormat("AccountMgr::CreateAccount({}) failed with result {}", username, std::uint32_t(result));
        return {};
    }
    step = Step::Failed;
    s.stop = "no usable pool account name came up";
    return {};
}

Step MakeOne(State& s)
{
    std::uint32_t const cap = MaxCharacters();
    if (s.poolCharacters >= cap)
    {
        s.stop = Trinity::StringFormat("the pool's cap of {} character(s) is reached (TortoiseBots.Pool.MaxCharacters)", cap);
        return Step::Failed;
    }

    world::PoolComposition const composition = world::CompositionAt(s.serial, urand(0, 0xffff));
    std::uint8_t const gender = world::GenderAt(urand(0, 1));
    std::string const name = PickBotCharacterName(composition.race, composition.klass, gender);
    if (name.empty())
    {
        // The name service already tried its pools and the fallback: one more tick, then the job stops rather than spin.
        if (++s.nameTries >= 5)
        {
            s.stop = "no usable character name came up";
            return Step::Failed;
        }
        return Step::Retry;
    }
    s.nameTries = 0;

    Step step = Step::Made;
    ChosenAccount const chosen = AccountFor(s, step);
    if (!chosen.id)
        return step;

    // The character's claim, before the core's creation: a crash after the character exists leaves this row to adopt.
    Character pending;
    pending.name = name;
    pending.accountId = chosen.id;
    pending.race = composition.race;
    pending.klass = composition.klass;
    pending.gender = gender;
    pending.state = world::PoolRowState::Creating;
    pending.created = std::int64_t(std::time(nullptr));
    if (!StoreCharacter(pending))
    {
        s.stop = name + " could not be reserved in the pool registry";
        return Step::Failed;
    }

    ObjectGuid guid = sCharacterCache->GetCharacterGuidByName(name);
    if (guid.IsEmpty())
    {
        std::string const error = BotMgr::Instance().CreateCharacter(chosen.id, name, composition.race, composition.klass, gender);
        if (!error.empty())
        {
            // The core made no character: drop the pool's row only, and stop (the spec: never retry into a loop).
            DeleteCharacterRow(name);
            s.stop = "the core refused to create " + name + ": " + error;
            return Step::Failed;
        }
        guid = sCharacterCache->GetCharacterGuidByName(name);
    }
    else if (sCharacterCache->GetCharacterAccountIdByName(name) != chosen.id)
    {
        DeleteCharacterRow(name);
        s.stop = name + " already exists on another account";
        return Step::Failed;
    }

    if (guid.IsEmpty())
    {
        // The row stays creating; the reconciliation adopts the character (by name, in the cache) at the next start.
        s.stop = name + " was created but is not in the character cache";
        return Step::Failed;
    }

    Character done = pending;
    done.guid = guid.GetCounter();
    done.state = world::PoolRowState::Ready;
    if (!UpdateCharacter(done))
    {
        s.stop = name + " was created but not registered in the pool (see the error line)";
        return Step::Failed;
    }

    Account account;
    if (FindAccountRow(chosen.username, account) && account.state != world::PoolRowState::Ready)
    {
        account.state = world::PoolRowState::Ready;
        UpdateAccount(account);
    }

    ++s.serial;
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool character {} (#{}) created: race {} class {} gender {} on account #{}",
        name, done.guid, uint32(composition.race), uint32(composition.klass), uint32(gender), chosen.id);
    return Step::Made;
}

} // namespace

void Reconcile()
{
    if (!Enabled())
        return;
    Rows rows = ReadRows();
    bool const anyClaim = std::any_of(rows.accounts.begin(), rows.accounts.end(), [](Account const& row) { return row.state == world::PoolRowState::Creating; })
        || std::any_of(rows.characters.begin(), rows.characters.end(), [](Character const& row) { return row.state == world::PoolRowState::Creating; });
    if (!anyClaim)
    {
        // No unfinished creation: only the ready rows' identity is checked (and a stale one marked), once.
        (void)Accounts();
        (void)Characters();
        return;
    }

    std::size_t finished = 0, removed = 0, dropped = 0, stale = 0;
    // 1. The character claims: finish the one that exists on its account, drop the one never made, mark the name somebody else's.
    for (Character const& claim : rows.characters)
    {
        if (claim.state != world::PoolRowState::Creating)
            continue;
        Account const* account = nullptr;
        for (Account const& row : rows.accounts)
            if (row.id && row.id == claim.accountId)
                account = &row;
        world::PoolAccountCheck const check = account ? CheckAccount(*account) : world::PoolAccountCheck::NoAccount;
        ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(claim.name);
        bool const found = !guid.IsEmpty();
        bool const onAccount = found && sCharacterCache->GetCharacterAccountIdByName(claim.name) == claim.accountId;
        switch (world::DecidePoolCharacter(check, found, onAccount))
        {
            case world::PoolCharacterAction::Finish:
            {
                Character done = claim;
                done.guid = guid.GetCounter();
                done.state = world::PoolRowState::Ready;
                if (UpdateCharacter(done))
                    ++finished;
                break;
            }
            case world::PoolCharacterAction::DropRow:
                if (DeleteCharacterRow(claim.name))
                    ++dropped;
                break;
            case world::PoolCharacterAction::MarkStale:
            {
                Character row = claim;
                row.state = world::PoolRowState::Stale;
                if (UpdateCharacter(row))
                    ++stale;
                break;
            }
        }
    }

    // 2. The account claims: the id may have been written or not; the name and stamp decide whether the account is the pool's.
    rows = ReadRows();
    for (Account claim : rows.accounts)
    {
        if (claim.state != world::PoolRowState::Creating)
            continue;
        world::PoolAccountCheck check = CheckAccount(claim);
        if (check == world::PoolAccountCheck::NoAccount)
        {
            if (!claim.id)
            {
                // A crash between CreateAccount and the id write: resolve the name; the stamp says whether it is ours.
                std::uint32_t const accountId = AccountMgr::GetId(claim.username);
                if (!accountId)
                {
                    // Nothing was created under the claim: drop the row only.
                    if (DeleteAccountRow(claim.username))
                        ++dropped;
                    continue;
                }
                claim.id = accountId;
                check = CheckAccount(claim);
            }
            if (check == world::PoolAccountCheck::NoAccount)
            {
                // The account manager did not answer for the id: leave the claim to the next start, never guess.
                TC_LOG_ERROR("tortoisebots", "TortoiseBots: the pool claim {} (#{}) cannot be checked now; it stays for the next start", claim.username, claim.id);
                continue;
            }
        }
        bool hasReadyCharacter = false;
        for (Character const& row : rows.characters)
            if (row.accountId == claim.id && row.state == world::PoolRowState::Ready)
                hasReadyCharacter = true;

        switch (world::DecidePoolAccount(check, hasReadyCharacter))
        {
            case world::PoolAccountAction::Finish:
                claim.state = world::PoolRowState::Ready;
                if (UpdateAccount(claim))
                    ++finished;
                break;
            case world::PoolAccountAction::RemoveAccount:
                if (AccountMgr::DeleteAccount(claim.id) != AccountOpResult::AOR_OK)
                {
                    // Not removed now: the claim stays and the next start tries again (nothing of it is used meanwhile).
                    TC_LOG_ERROR("tortoisebots", "TortoiseBots: pool account {} (#{}) has no character and could not be deleted; the claim stays for the next start",
                        claim.username, claim.id);
                    continue;
                }
                for (Character const& row : rows.characters)
                    if (row.accountId == claim.id)
                        DeleteCharacterRow(row.name);
                if (DeleteAccountRow(claim.username))
                    ++removed;
                break;
            case world::PoolAccountAction::DropRow:
                if (DeleteAccountRow(claim.username))
                    ++dropped;
                break;
            case world::PoolAccountAction::MarkStale:
                claim.state = world::PoolRowState::Stale;
                if (UpdateAccount(claim))
                    ++stale;
                break;
        }
    }

    Invalidate();
    if (finished || removed || dropped || stale)
        TC_LOG_INFO("tortoisebots", "TortoiseBots: pool reconciliation: finished {}, deleted {} pool account(s) with no character, dropped {} claim row(s), marked {} stale",
            finished, removed, dropped, stale);
}

CreateStart StartCreate(std::uint32_t count)
{
    CreateStart start;
    if (!Enabled())
    {
        start.message = "the pool is off: TortoiseBots.Pool.Enable = 0, or its tables are missing (see the error line)";
        return start;
    }
    std::uint32_t const rate = CreatePerMinute();
    if (!rate)
    {
        start.message = "TortoiseBots.Pool.CreatePerMinute is 0: nothing may be created";
        return start;
    }
    State& s = Get();
    if (s.remaining)
    {
        start.message = Trinity::StringFormat("a creation is already running: {} character(s) left", s.remaining);
        return start;
    }
    if (!count)
    {
        start.message = "name how many characters to create: `.tb pool create <n>`";
        return start;
    }

    // Nothing new starts on top of a creation that stopped halfway.
    Reconcile();

    std::uint32_t const cap = MaxCharacters();
    std::uint32_t const present = PoolCharacters();
    std::uint32_t const allowed = world::AllowedPoolCharacters(count, present, cap);
    if (!allowed)
    {
        start.message = Trinity::StringFormat("the pool holds {} character(s), its cap is {} (TortoiseBots.Pool.MaxCharacters): nothing was created", present, cap);
        return start;
    }

    std::uint32_t const asked = count;
    count = allowed;
    s.remaining = count;
    s.created = 0;
    s.skipped = 0;
    s.stop.clear();
    s.nameTries = 0;
    s.intervalMs = std::max<std::uint32_t>(1, 60000 / rate);
    s.nextMs = 0;
    s.serial = std::uint32_t(Characters().size());
    s.nextAccount = 0;
    s.poolCharacters = present;
    start.started = true;
    if (count != asked)
        start.message = Trinity::StringFormat("the pool holds {} of its cap of {} character(s): creating the {} that fit (of {} asked), at {} per minute", present, cap, count, asked, rate);
    else
        start.message = Trinity::StringFormat("creating {} pool character(s) at {} per minute", count, rate);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool create started: {} character(s) at {} per minute (pool {} of cap {})", count, rate, present, cap);
    return start;
}

bool Creating()
{
    return Get().remaining != 0;
}

void CreateUpdate(std::uint32_t diff)
{
    State& s = Get();
    if (!s.remaining)
        return;
    if (s.nextMs > diff)
    {
        s.nextMs -= diff;
        return;
    }
    s.nextMs = s.intervalMs;
    switch (MakeOne(s))
    {
        case Step::Made:
            ++s.created;
            ++s.poolCharacters;
            if (--s.remaining == 0)
                Finish(s, "the request is complete");
            break;
        case Step::Retry:
            break;
        case Step::Failed:
            Finish(s, s.stop);
            break;
    }
}

} // namespace pool
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace pool
{

void Reconcile() {}

CreateStart StartCreate(std::uint32_t /*count*/)
{
    CreateStart start;
    start.message = "the bot engine is not built in (TORTOISEBOTS_SLICE1 is off): the pool can create nothing";
    return start;
}

void CreateUpdate(std::uint32_t /*diff*/) {}

bool Creating()
{
    return false;
}

} // namespace pool
} // namespace TortoiseBots

#endif
