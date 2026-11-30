#include "../ai/playerbot/JumpPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

int main()
{
    std::cout << "Starting TortoiseBots jump policy tests...\n";

    // Dungeons and raids (Map::IsDungeon()): no jumping.
    CHECK(!ai::JumpAllowedOnMap(true, false));
    std::cout << "  [PASS] no automatic jumps in dungeons/raids\n";

    // An explicit player order still works there.
    CHECK(ai::JumpAllowedOnMap(true, true));
    std::cout << "  [PASS] explicit jump order allowed in dungeons\n";

    // Open world and battlegrounds: unchanged.
    CHECK(ai::JumpAllowedOnMap(false, false));
    CHECK(ai::JumpAllowedOnMap(false, true));
    std::cout << "  [PASS] jumps allowed elsewhere\n";

    // The kit gate: open-world bot without a real player master always passes.
    CHECK(ai::JumpKitAllowed(false, false, false, false));
    std::cout << "  [PASS] open-world bot with no real master\n";

    // A real player's companion needs JumpWithPlayer outside a battleground.
    CHECK(!ai::JumpKitAllowed(true, false, false, false));
    CHECK(ai::JumpKitAllowed(true, false, true, false));
    std::cout << "  [PASS] real-player master needs JumpWithPlayer\n";

    // A battleground needs JumpInBg, except that JumpWithPlayer already allows a real player's bot there.
    CHECK(!ai::JumpKitAllowed(false, true, false, false));
    CHECK(ai::JumpKitAllowed(false, true, false, true));
    CHECK(ai::JumpKitAllowed(true, true, true, false));
    CHECK(ai::JumpKitAllowed(true, true, true, true));
    std::cout << "  [PASS] battleground gated by JumpInBg/JumpWithPlayer\n";

    // The build-time chance roll: zero never passes, a pass needs roll < chance.
    CHECK(!ai::JumpChancePasses(0.0f, 0.0f));
    CHECK(!ai::JumpChancePasses(0.5f, 0.5f));
    CHECK(ai::JumpChancePasses(0.5f, 0.499f));
    CHECK(ai::JumpChancePasses(1.0f, 0.999f));
    std::cout << "  [PASS] chance roll\n";

    std::cout << "All TortoiseBots jump policy tests passed.\n";
    return 0;
}
