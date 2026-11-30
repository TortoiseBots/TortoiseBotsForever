#include "../ai/playerbot/WanderBandPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::WanderBand;
using ai::WanderBandFromFreeMove;

int main()
{
    std::cout << "Starting TortoiseBots wander-band policy tests...\n";

    // canReachNear/canReachFar are the `can free move` answers at
    // AiPlayerbot.WanderMinDistance and WanderMaxDistance. Those radii are
    // numbered from the follow centre outward, so reaching the near radius
    // always reaches the far one; the pair the other way round is a
    // misconfigured band.
    CHECK(WanderBandFromFreeMove(true, true) == WanderBand::Near);
    CHECK(WanderBandFromFreeMove(false, true) == WanderBand::Medium);
    CHECK(WanderBandFromFreeMove(false, false) == WanderBand::Far);
    std::cout << "  [PASS] within the near radius, between the radii, past the far radius\n";

    // A band with the minimum above the maximum used to fire the far and near
    // rows together; the outer radius wins so the bot is put back on its leash.
    CHECK(WanderBandFromFreeMove(true, false) == WanderBand::Far);
    std::cout << "  [PASS] an inverted band still follows back\n";

    // Exactly one row fires per tick, whatever the two answers are.
    for (int near = 0; near < 2; ++near)
        for (int far = 0; far < 2; ++far)
        {
            WanderBand band = WanderBandFromFreeMove(near != 0, far != 0);
            int active = (band == WanderBand::Near) + (band == WanderBand::Medium) + (band == WanderBand::Far);
            CHECK(active == 1);
        }
    std::cout << "  [PASS] the three bands stay exclusive\n";

    std::cout << "All wander-band policy tests passed.\n";
    return 0;
}
