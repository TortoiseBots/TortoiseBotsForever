// Standalone test for the living auction house's shipped choices:
//   * runtime/policy/ah/AhSellerTeleportPolicy.h - when the organic seller lift may move a bot onto a house;
//   * runtime/policy/ah/TradingLeasePolicy.h    - how long the post lease after a lift lasts;
//   * the shipped defaults: the living loop on (TortoiseBots.World.Auction, AhMarketEnabled, AhMarketBuyer)
//     and the offline seller's owner-chosen on/300 per house (a recorded deviation from TortoiseBots).
//
// Build and run (from the repository root):
//   g++ -std=c++17 -Wall -Wextra -pedantic tools/test_ah_seller_lift_policy.cpp -o /tmp/test_ah_seller_lift_policy
//   /tmp/test_ah_seller_lift_policy

#include "../runtime/policy/ah/AhSellerTeleportPolicy.h"
#include "../runtime/policy/ah/TradingLeasePolicy.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

std::string TemplateValue(char const* path, std::string const& key)
{
    std::ifstream in(path);
    if (!in.good())
    {
        std::fprintf(stderr, "FAIL cannot open %s\n", path);
        std::exit(1);
    }
    std::string line;
    while (std::getline(in, line))
    {
        if (line.rfind(key, 0) != 0)
            continue;
        std::string rest = line.substr(key.size());
        std::size_t eq = rest.find('=');
        if (eq == std::string::npos)
            continue;
        std::istringstream value(rest.substr(eq + 1));
        std::string token;
        value >> token;
        return token;
    }
    return {};
}
} // namespace

int main()
{
    // ---- The lift stays local: same map, and either a real auction-house trip or a house within 300 yd.
    CHECK(ai::kAhSellerLiftNearbyYd == 300.0f);
    CHECK(!ai::AhSellerTeleportAllowed(0, 1, true, 1.0f));   // cross-map, even on a trip
    CHECK(!ai::AhSellerTeleportAllowed(0, 1, false, 1.0f));
    CHECK(!ai::AhSellerTeleportAllowed(1, 0, true, 0.0f));
    CHECK(ai::AhSellerTeleportAllowed(1, 1, true, 5000.0f)); // on a trip: distance does not bind
    CHECK(ai::AhSellerTeleportAllowed(1, 1, false, 0.0f));
    CHECK(ai::AhSellerTeleportAllowed(0, 0, false, 300.0f)); // the bound itself is allowed
    CHECK(!ai::AhSellerTeleportAllowed(0, 0, false, 300.01f));
    CHECK(!ai::AhSellerTeleportAllowed(0, 0, false, 900.0f));

    // ---- The lease outlives the next default pass and stays bounded at both ends.
    CHECK(ai::kTradingTripLeaseMinMs == 180000);
    CHECK(ai::kTradingTripLeaseMaxMs == 600000);
    CHECK(ai::TradingTripLeaseMs(0) == ai::kTradingTripLeaseMinMs);
    CHECK(ai::TradingTripLeaseMs(5000) == ai::kTradingTripLeaseMinMs);
    CHECK(ai::TradingTripLeaseMs(60000) == ai::kTradingTripLeaseMinMs);
    CHECK(ai::TradingTripLeaseMs(120000) == 300000); // two default passes (120 s) plus a minute
    CHECK(ai::TradingTripLeaseMs(250000) == 560000);
    CHECK(ai::TradingTripLeaseMs(300000) == ai::kTradingTripLeaseMaxMs);
    CHECK(ai::TradingTripLeaseMs(3600000) == ai::kTradingTripLeaseMaxMs);

    // ---- A fresh server ships the living loop on: both organic sides and the module gate.
    CHECK(TemplateValue("forever/conf/tortoisebots.conf.dist", "TortoiseBots.World.Auction") == "1");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhMarketEnabled") == "1");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhMarketBuyer") == "1");

    // ---- The standalone seller keeps the owner's on/few-hundred choice (TortoiseBots ships off/3000).
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Enabled") == "1");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Alliance.MinItems") == "300");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Alliance.MaxItems") == "300");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Horde.MinItems") == "300");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Horde.MaxItems") == "300");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Neutral.MinItems") == "300");
    CHECK(TemplateValue("forever/conf/aiplayerbot.conf.dist", "AiPlayerbot.AhBot.Neutral.MaxItems") == "300");

    std::printf("OK: %d checks\n", checks);
    return 0;
}
