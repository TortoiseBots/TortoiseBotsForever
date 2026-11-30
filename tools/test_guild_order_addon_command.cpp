// Standalone test for the addon `order` line grammar
// (forever/src/host/TbAddonOrdersPure.h): which handler a line reaches and the
// exact argument it reads. A give line once reached its parser without the
// bot ("craft 2996 1 inf bring=2589"), so the parser read the kind as the bot,
// the item as the amount and refused every addon create.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic -I. tools/test_guild_order_addon_command.cpp -o /tmp/test_order_command
//   /tmp/test_order_command
#include "../forever/src/host/TbAddonOrdersPure.h"

#include <cstdio>
#include <string>

namespace orders = TortoiseBots::addonorders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { if (!((a) == (b))) { ++failures; std::printf("FAIL line %d:\n  got: %s\n  want: %s\n", __LINE__, std::string(a).c_str(), std::string(b).c_str()); } } while (0)

int main()
{
    // The give line the addon sends (BotOrder.lua SendOrderGive) keeps the bot
    // in the tail the give parser reads.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Livebb craft 2996 1 inf bring=2589");
        CHECK(cmd.kind == orders::OrderCommandKind::Create);
        CHECK_EQ(cmd.bot, "Livebb");
        CHECK_EQ(cmd.tail, "Livebb craft 2996 1 inf bring=2589");
        orders::GiveArgs give;
        CHECK(orders::ParseGiveArgs(cmd.tail, give));
        CHECK_EQ(give.bot, "Livebb");
        CHECK_EQ(give.kind, "craft");
        CHECK_EQ(std::to_string(give.itemId), "2996");
        CHECK_EQ(std::to_string(give.amount), "1");
        CHECK(give.hasHours && give.hours == 0);
        CHECK(give.bring.size() == 1 && give.bring[0] == 2589);
    }

    // The keep/stock watch line, in the addon's own option order.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Goldie farm 2318 20 3 keep");
        CHECK(cmd.kind == orders::OrderCommandKind::Create);
        CHECK_EQ(cmd.bot, "Goldie");
        orders::GiveArgs give;
        CHECK(orders::ParseGiveArgs(cmd.tail, give));
        CHECK_EQ(give.bot, "Goldie");
        CHECK_EQ(give.kind, "farm");
        CHECK_EQ(std::to_string(give.itemId), "2318");
        CHECK_EQ(std::to_string(give.amount), "20");
        CHECK(give.hasHours && give.hours == 3);
        CHECK(give.keep);
    }

    // Buy is a create the handler then refuses; the verb still reaches it.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Goldie buy 2589 20");
        CHECK(cmd.kind == orders::OrderCommandKind::Create);
        orders::GiveArgs give;
        CHECK(orders::ParseGiveArgs(cmd.tail, give));
        CHECK_EQ(give.kind, "buy");
    }

    // The preview line reaches the preview parser with the bot too.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Livebb preview craft 2996 1 bring=2589");
        CHECK(cmd.kind == orders::OrderCommandKind::Preview);
        CHECK_EQ(cmd.bot, "Livebb");
        orders::PreviewArgs preview;
        CHECK(orders::ParsePreviewArgs(cmd.tail, preview));
        CHECK_EQ(preview.bot, "Livebb");
        CHECK_EQ(preview.kind, "craft");
        CHECK_EQ(std::to_string(preview.itemId), "2996");
        CHECK_EQ(std::to_string(preview.amount), "1");
        CHECK(preview.bring.size() == 1 && preview.bring[0] == 2589);
    }

    // Every other bot-first verb reads the bot alone.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Livebb cancel");
        CHECK(cmd.kind == orders::OrderCommandKind::Cancel);
        CHECK_EQ(cmd.bot, "Livebb");
        CHECK_EQ(cmd.tail, "Livebb");

        cmd = orders::ParseOrderCommand("Livebb steps");
        CHECK(cmd.kind == orders::OrderCommandKind::Steps);
        CHECK_EQ(cmd.tail, "Livebb");

        cmd = orders::ParseOrderCommand("Livebb meet");
        CHECK(cmd.kind == orders::OrderCommandKind::Meet);
        CHECK_EQ(cmd.tail, "Livebb");
    }

    // Enchant is its own create form, bot first like the give.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("Livebb enchant 7428 inf");
        CHECK(cmd.kind == orders::OrderCommandKind::Enchant);
        CHECK_EQ(cmd.bot, "Livebb");
        CHECK_EQ(cmd.tail, "Livebb enchant 7428 inf");
    }

    // Read verbs: no bot, and the argument is what follows the verb.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("list");
        CHECK(cmd.kind == orders::OrderCommandKind::List);
        CHECK(cmd.tail.empty());

        cmd = orders::ParseOrderCommand("access");
        CHECK(cmd.kind == orders::OrderCommandKind::Access);

        cmd = orders::ParseOrderCommand("rank 2");
        CHECK(cmd.kind == orders::OrderCommandKind::Rank);
        CHECK_EQ(cmd.tail, "2");

        cmd = orders::ParseOrderCommand("reassign Alpha Beta");
        CHECK(cmd.kind == orders::OrderCommandKind::Reassign);
        CHECK_EQ(cmd.tail, "Alpha Beta");

        cmd = orders::ParseOrderCommand("search craft #ore");
        CHECK(cmd.kind == orders::OrderCommandKind::Search);
        CHECK_EQ(cmd.tail, "craft #ore");

        cmd = orders::ParseOrderCommand("search Livebb craft linen cloth");
        CHECK(cmd.kind == orders::OrderCommandKind::Search);
        CHECK_EQ(cmd.tail, "Livebb craft linen cloth");
    }

    // Case does not change the verb; the named bot keeps the typed case.
    {
        orders::OrderCommand cmd = orders::ParseOrderCommand("LIVEBB CRAFT 2996 1");
        CHECK(cmd.kind == orders::OrderCommandKind::Create);
        CHECK_EQ(cmd.bot, "LIVEBB");
        orders::GiveArgs give;
        CHECK(orders::ParseGiveArgs(cmd.tail, give));
        CHECK_EQ(give.kind, "craft");
    }

    // Lines no verb owns are refused with a message.
    {
        for (char const* line : {"", "   ", "Livebb", "Livebb dance 1 2"})
        {
            orders::OrderCommand cmd = orders::ParseOrderCommand(line);
            CHECK(cmd.kind == orders::OrderCommandKind::Invalid);
            CHECK(!cmd.error.empty());
        }
    }

    if (failures == 0)
        std::printf("test_guild_order_addon_command ok\n");
    return failures ? 1 : 0;
}
