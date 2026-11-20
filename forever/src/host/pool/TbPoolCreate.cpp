// W0 (FOREVER-W0-W4-SPEC.md, round W0-A): creation of the pool's characters, see TbPoolCreate.h. Everything runs on the world thread:
// the schema guard, the registry writes and the core's own character creation. One character per tick at most, paced by
// TortoiseBots.Pool.CreatePerMinute, so `.tb pool create 200` is a job of about seven minutes and never a burst.
#include "host/pool/TbPoolCreate.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <string>

#ifdef TORTOISEBOTS_SLICE1

#include "host/pool/TbPoolRegistry.h"
#include "TbBotMgr.h"

#include "ai/playerbot/policy/world/PoolCompositionPolicy.h"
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

// 9999 accounts is far beyond any pool the spec asks for, and keeps `TBPOOL<nnnn>` inside the core's 16-character account name.
constexpr std::uint32_t kHighestAccount = 9999;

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

// `TBPOOL<number>`, and the number after it for the next attempt.
std::string AccountNameFor(std::uint32_t& number)
{
    if (!number)
    {
        std::string const next = NextAccountName();        // TBPOOL0001 when the registry is empty
        number = std::uint32_t(std::strtoul(next.c_str() + 6, nullptr, 10));
    }
    return Trinity::StringFormat("TBPOOL{:04}", number);
}

// The account this character goes on: one of the registry's with room, else a new one through `AccountMgr::CreateAccount`. Empty
// `accountId` means Step::Retry or Step::Failed, which `why` then explains.
std::uint32_t AccountFor(State& s, Step& step)
{
    if (std::uint32_t const room = AccountWithRoom())
        return room;
    if (s.nextAccount > kHighestAccount)
    {
        step = Step::Failed;
        s.stop = "the pool's account range TBPOOL0001-9999 is used up";
        return 0;
    }
    std::uint32_t number = s.nextAccount;
    std::string const username = AccountNameFor(number);
    s.nextAccount = number + 1;
    std::string password = RandomPassword();
    // ForeverCore's CreateAccount is a member of the account manager (`sAccountMgr`), not a static (AccountMgr.h:68,105).
    AccountOpResult const result = sAccountMgr->CreateAccount(username, password);
    std::fill(password.begin(), password.end(), '\0');       // the random password is not kept, logged or stored
    if (result == AccountOpResult::AOR_NAME_ALREADY_EXIST)
    {
        // An account of a name the pool would use is not in the registry: it is somebody else's and is never touched.
        ++s.skipped;
        TC_LOG_INFO("tortoisebots", "TortoiseBots: pool account {} already exists outside the pool registry: skipped", username);
        step = Step::Retry;
        return 0;
    }
    if (result != AccountOpResult::AOR_OK)
    {
        // U4 of the spec: a core that cannot create an account (no Battle.net account, say) stops creation with the result code.
        step = Step::Failed;
        s.stop = Trinity::StringFormat("AccountMgr::CreateAccount({}) failed with result {}", username, uint32(result));
        return 0;
    }
    std::uint32_t const accountId = AccountMgr::GetId(username);
    if (!accountId)
    {
        step = Step::Failed;
        s.stop = "the account " + username + " was created but its id cannot be read";
        return 0;
    }
    Account row;
    row.id = accountId;
    row.username = username;
    row.created = std::int64_t(std::time(nullptr));
    if (!StoreAccount(row))
    {
        step = Step::Failed;
        s.stop = "the account " + username + " was created but not registered (see the error line)";
        return 0;
    }
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool account {} (#{}) created", username, accountId);
    return accountId;
}

Step MakeOne(State& s)
{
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
    std::uint32_t const accountId = AccountFor(s, step);
    if (!accountId)
        return step;

    std::string const error = BotMgr::Instance().CreateCharacter(accountId, name, composition.race, composition.klass, gender);
    if (!error.empty())
    {
        s.stop = "the core refused to create " + name + ": " + error;
        return Step::Failed;
    }
    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
    if (guid.IsEmpty())
    {
        s.stop = name + " was created but is not in the character cache";
        return Step::Failed;
    }

    Character character;
    character.guid = guid.GetCounter();
    character.accountId = accountId;
    character.race = composition.race;
    character.klass = composition.klass;
    character.gender = gender;
    character.created = std::int64_t(std::time(nullptr));
    if (!StoreCharacter(character))
    {
        s.stop = name + " was created but not registered in the pool (see the error line)";
        return Step::Failed;
    }
    ++s.serial;
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool character {} (#{}) created: race {} class {} gender {} on account #{}",
        name, character.guid, uint32(composition.race), uint32(composition.klass), uint32(gender), accountId);
    return Step::Made;
}
} // namespace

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
    count = std::min<std::uint32_t>(count, 10000);
    s.remaining = count;
    s.created = 0;
    s.skipped = 0;
    s.stop.clear();
    s.nameTries = 0;
    s.intervalMs = std::max<std::uint32_t>(1, 60000 / rate);
    s.nextMs = 0;
    s.serial = std::uint32_t(Characters().size());
    s.nextAccount = 0;
    start.started = true;
    start.message = Trinity::StringFormat("creating {} pool character(s) at {} per minute", count, rate);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: pool create started: {} character(s) at {} per minute", count, rate);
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
