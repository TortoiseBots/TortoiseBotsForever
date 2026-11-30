#include "../runtime/PoolBotIdentityPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using TortoiseBots::BotIdentityFlags;
using TortoiseBots::BoostedKillXp;
using TortoiseBots::EngineAnswersPoolBot;
using TortoiseBots::PoolXpMultiplierApplies;

namespace
{
BotIdentityFlags Flags(bool bot, bool pool, bool owned = false, bool free = false, bool master = false, bool hired = false)
{
    BotIdentityFlags flags;
    flags.bot = bot;
    flags.pool = pool;
    flags.owned = owned;
    flags.free = free;
    flags.master = master;
    flags.hired = hired;
    return flags;
}
}

int main()
{
    std::cout << "Starting TortoiseBots pool-bot identity tests...\n";

    // The only yes: a bot the pool scheduler logged in, masterless or bound.
    CHECK(EngineAnswersPoolBot(Flags(true, true)));
    CHECK(EngineAnswersPoolBot(Flags(true, true, false, true)));

    // A hire, an owner's alt, a console login and a free bot the pool did not start answer no.
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, true, true)));   // hire, master bound
    CHECK(!EngineAnswersPoolBot(Flags(true, false, true, false, true, false)));   // owned alt
    CHECK(!EngineAnswersPoolBot(Flags(true, false, true, true, false, false)));   // alt playing on its own
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, true, false, false)));  // free bot, not the pool's
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, true, false)));  // console login with a master
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, false, false))); // a bot with no pool flag

    // A real player and a character the host does not run are never pool bots, whatever the flags say.
    CHECK(!EngineAnswersPoolBot(Flags(false, false)));
    CHECK(!EngineAnswersPoolBot(Flags(false, true)));

    std::cout << "  [PASS] only a pool-scheduled bot is a pool bot\n";

    // The experience multiplier: a free masterless pool bot at a rate above 1.
    BotIdentityFlags freePool = Flags(true, true, false, true);
    CHECK(PoolXpMultiplierApplies(freePool, 3.0f));
    CHECK(PoolXpMultiplierApplies(freePool, 1.5f));
    CHECK(!PoolXpMultiplierApplies(freePool, 1.0f));            // the default changes nothing
    CHECK(!PoolXpMultiplierApplies(Flags(true, true, false, false, false, false), 3.0f)); // a pool bot with a master
    CHECK(!PoolXpMultiplierApplies(Flags(true, true, false, true, true, false), 3.0f));   // bound
    CHECK(!PoolXpMultiplierApplies(Flags(true, true, true, true), 3.0f));                 // alt playing on its own
    CHECK(!PoolXpMultiplierApplies(Flags(true, true, false, true, false, true), 3.0f));   // a hire
    CHECK(!PoolXpMultiplierApplies(Flags(true, false, false, true), 3.0f));               // free bot, not the pool's
    CHECK(!PoolXpMultiplierApplies(Flags(false, false), 3.0f));                           // a real player
    CHECK(!PoolXpMultiplierApplies(freePool, 0.5f));                                      // below the server rate
    std::cout << "  [PASS] the multiplier is the free pool bot's only\n";

    // The amount: three times by default, unchanged at 1, truncated as the legacy action did.
    CHECK(BoostedKillXp(7, 3.0f) == 21);
    CHECK(BoostedKillXp(100, 1.0f) == 100);
    CHECK(BoostedKillXp(100, 0.5f) == 100);
    CHECK(BoostedKillXp(3, 1.5f) == 4);   // 4.5 truncated
    CHECK(BoostedKillXp(0, 3.0f) == 0);
    std::cout << "  [PASS] the multiplier and its truncation\n";

    std::cout << "All pool-bot identity checks PASSED!\n";
    return 0;
}
