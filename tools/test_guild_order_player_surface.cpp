// Standalone test for the player guild-order surface (TBF #615): the Buy
// switch gate and the addon's enchant search / Meet reply shapes, built from
// the same headers the host and the addon verb use.
//   g++ -std=c++17 -Wall -Wextra tools/test_guild_order_player_surface.cpp -o /tmp/test_guild_order_player_surface
//   /tmp/test_guild_order_player_surface
#include "../forever/src/host/TbAddonOrdersPure.h"
#include "../runtime/GuildOrderPlayerBuyPolicy.h"

#include <cstdio>
#include <string>
#include <vector>

namespace orders = TortoiseBots::addonorders;
using namespace TortoiseBots::GuildOrders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
#define CHECK_EQ(got, want) do { ++checks; std::string const g = (got); std::string const w = (want); \
    if (g != w) { ++failures; std::printf("FAIL line %d:\n  got: %s\n  want: %s\n", __LINE__, g.c_str(), w.c_str()); } } while (0)

static int checks = 0;

static orders::Record Row(std::string kind, std::vector<std::pair<std::string, std::string>> pairs)
{
    orders::Record rec;
    rec.kind = std::move(kind);
    rec.pairs = std::move(pairs);
    return rec;
}

int main()
{
    // The player Buy switch is the one gate the addon give, preview and
    // search share; off refuses, on accepts.
    CHECK(PlayerBuyOrderRefused(OrderType::Buy, false));
    CHECK(!PlayerBuyOrderRefused(OrderType::Buy, true));
    CHECK(!PlayerBuyOrderRefused(OrderType::Farm, false));
    CHECK(!PlayerBuyOrderRefused(OrderType::Craft, false));
    CHECK(!PlayerBuyOrderRefused(OrderType::Enchant, false));
    CHECK_EQ(PlayerBuyRefusalCode(), "buy-disabled");
    CHECK_EQ(PlayerBuyCapToken(), "guild-order-nobuy");

    // A per-bot enchant search row becomes the TBM:ORDER_ENCHANT line the
    // addon's picker reads.
    {
        std::vector<orders::Record> reply = {
            Row("orderitem", { { "spell", "7428" }, { "name", "Enchant Bracer - Stamina" },
                { "slot", "bracer" }, { "reqskill", "265" }, { "verdict", "ok" },
                { "reagents", "10940:1:3" } }),
        };
        std::vector<std::string> const lines = orders::EnchantLines(reply);
        CHECK(lines.size() == 3);
        if (lines.size() == 3)
        {
            CHECK_EQ(lines[0], "TBM:ORDER_ENCHANTS_BEGIN|1");
            CHECK_EQ(lines[1], "TBM:ORDER_ENCHANT|7428|Enchant Bracer - Stamina|bracer|265|ok|10940:1:3");
            CHECK_EQ(lines[2], "TBM:ORDER_ENCHANTS_END");
        }
        CHECK(orders::EnchantLines({}).size() == 2);
    }

    // A guild-wide enchant result names the spell, not an item; Unknown kind
    // and missing optional fields still line up with the addon's fields.
    {
        std::vector<orders::Record> reply = {
            Row("orderwho", { { "type", "enchant" }, { "spell", "7428" },
                { "name", "Enchant Bracer - Stamina" }, { "slot", "bracer" }, { "reqskill", "265" },
                { "bots", "Goldie:265:3:3:yes" } }),
            Row("orderwho", { { "type", "craft" }, { "item", "3860" }, { "name", "Iron Buckle" },
                { "quality", "2" }, { "reqskill", "165" }, { "bots", "Goldie:165:3:3:no" } }),
        };
        std::vector<std::string> const lines = orders::WhoLines(reply);
        CHECK(lines.size() == 4);
        if (lines.size() == 4)
        {
            CHECK_EQ(lines[0], "TBM:ORDER_WHO_BEGIN|enchant|2");
            CHECK_EQ(lines[1], "TBM:ORDER_WHO|enchant|7428|Enchant Bracer - Stamina|-|bracer|265|Goldie:265:3:3:1");
            CHECK_EQ(lines[2], "TBM:ORDER_WHO|craft|3860|Iron Buckle|2|-|165|Goldie:165:3:3:0");
            CHECK_EQ(lines[3], "TBM:ORDER_WHO_END");
        }
    }

    // Meet: the three accepted answers become the ACK detail the addon
    // greys/repaints on, and the host's refusal records keep their code.
    {
        for (std::string const status : { "coming", "later", "gathering" })
        {
            orders::MeetReplyView const got = orders::MeetReply({
                Row("guildorder", { { "op", "meet" }, { "status", status }, { "spell", "7428" } }),
            });
            CHECK(got.ok);
            CHECK_EQ(got.detail, status);
        }

        orders::MeetReplyView const cooldown = orders::MeetReply({
            Row("guildorder", { { "op", "meet" }, { "status", "refused" }, { "code", "cooldown" },
                { "wait", "3" } }),
        });
        CHECK(!cooldown.ok);
        CHECK_EQ(cooldown.code, "cooldown");
        CHECK_EQ(cooldown.message, "I just came for nothing. Try again in 3 min.");

        orders::MeetReplyView const notCapital = orders::MeetReply({
            Row("guildorder", { { "op", "meet" }, { "status", "refused" }, { "code", "notcapital" },
                { "msg", "Meet me in Stormwind." } }),
        });
        CHECK(!notCapital.ok);
        CHECK_EQ(notCapital.code, "notcapital");
        CHECK_EQ(notCapital.message, "Meet me in Stormwind.");

        orders::MeetReplyView const noOrder = orders::MeetReply({
            Row("error", { { "code", "noorder" }, { "cmd", "guildorder" },
                { "msg", "That bot has no enchant order from you." } }),
        });
        CHECK(!noOrder.ok);
        CHECK_EQ(noOrder.code, "noorder");
        CHECK_EQ(noOrder.message, "That bot has no enchant order from you.");
    }

    if (failures == 0)
        std::printf("guild order player surface: %d checks, all passed\n", checks);
    return failures != 0;
}
