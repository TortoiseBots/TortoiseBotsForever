// Standalone test for the `keep` whisper word's decision layer
// (ai/playerbot/strategy/actions/KeepItemPolicy.h): the policy words, the
// list form and the saved-pin name a `?` answer reads back.
//
// The text parsed here is the whisper's parameter, with the `keep` word itself
// already taken off by the chat command splitter: `keep need Cured` arrives as
// "need Cured", and a bare `keep` arrives empty.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic tools/test_keep_item_policy.cpp -o /tmp/test_keep_item
//   /tmp/test_keep_item

#include "../ai/playerbot/strategy/actions/KeepItemPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace ai::keepitem;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

int main()
{
    // A bare `keep`, and a policy word with no item, answer with the usage line.
    CHECK(!Parse("").ok);
    CHECK(!Parse("   ").ok);
    CHECK(!Parse("keep").ok);
    CHECK(!Parse("equip").ok);
    CHECK(!Parse("none").ok);

    // The item alone means "keep it": the whole text is the name or link.
    {
        Command const c = Parse("[Cured Leather Vest]");
        CHECK(c.ok);
        CHECK(!c.list);
        CHECK(c.pin == Pin::Keep);
        CHECK(c.query == "[Cured Leather Vest]");
    }
    {
        Command const c = Parse("Cured");
        CHECK(c.ok);
        CHECK(c.pin == Pin::Keep);
        CHECK(c.query == "Cured");
    }

    // Every policy word with an item.
    CHECK(Parse("none Cured").pin == Pin::None);
    CHECK(Parse("keep Cured").pin == Pin::Keep);
    CHECK(Parse("equip Cured").pin == Pin::Equip);
    CHECK(Parse("bag Cured").pin == Pin::Bag);
    CHECK(Parse("greed Cured").pin == Pin::Greed);
    CHECK(Parse("need Cured").pin == Pin::Need);
    CHECK(Parse("need Cured").query == "Cured");
    CHECK(Parse("need Cured").list == false);

    // Spaces around the item are not part of the search.
    CHECK(Parse("  need   Cured Leather  ").query == "Cured Leather");
    CHECK(Parse("need\tCured").pin == Pin::Need);
    CHECK(Parse("need\tCured").query == "Cured");

    // `?` lists everything, or the items it is given.
    {
        Command const all = Parse("?");
        CHECK(all.ok);
        CHECK(all.list);
        CHECK(all.query.empty());
    }
    {
        Command const one = Parse("? Cured");
        CHECK(one.ok);
        CHECK(one.list);
        CHECK(one.query == "Cured");
    }

    // Only the lowercase policy words are words; anything else is an item name.
    CHECK(Parse("Need Cured").pin == Pin::Keep);
    CHECK(Parse("Need Cured").query == "Need Cured");

    // The labels are TB's keepName table, read back in both directions.
    CHECK(std::string(Label(Pin::None)) == "do not keep");
    CHECK(std::string(Label(Pin::Keep)) == "keep");
    CHECK(std::string(Label(Pin::Equip)) == "equip");
    CHECK(std::string(Label(Pin::Greed)) == "buy or greed");
    CHECK(std::string(Label(Pin::Need)) == "buy or need");
    CHECK(std::string(Label(Pin::Bag)) == "keep in bag");
    CHECK(PinOfValue(0) == Pin::None);
    CHECK(PinOfValue(1) == Pin::Keep);
    CHECK(PinOfValue(2) == Pin::Equip);
    CHECK(PinOfValue(3) == Pin::Greed);
    CHECK(PinOfValue(4) == Pin::Need);
    CHECK(PinOfValue(5) == Pin::Bag);
    CHECK(PinOfValue(6) == Pin::None);
    CHECK(PinOfValue(255) == Pin::None);

    // A saved pin's value name carries the item id a `?` answer lists.
    CHECK(PinnedItemId("force item usage::12345") == 12345u);
    CHECK(PinnedItemId("force item usage::1") == 1u);
    CHECK(PinnedItemId("force item usage::0") == 0u);
    CHECK(PinnedItemId("force item usage::") == 0u);
    CHECK(PinnedItemId("force item usage") == 0u);
    CHECK(PinnedItemId("force item usage::12x") == 0u);
    CHECK(PinnedItemId("force item usage::-12") == 0u);
    CHECK(PinnedItemId("force item usage::999999999999") == 0u);
    CHECK(PinnedItemId("force item usage:123") == 0u);
    CHECK(PinnedItemId("item usage::123") == 0u);
    CHECK(PinnedItemId("") == 0u);

    std::printf("test_keep_item_policy: %d checks passed\n", checks);
    return 0;
}
