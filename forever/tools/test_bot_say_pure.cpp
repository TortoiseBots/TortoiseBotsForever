// Standalone test of the core-free say-row rules: forever/src/host/TbBotSayPure.h.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bot_say_pure.cpp -o /tmp/test_bot_say_pure && /tmp/test_bot_say_pure

#include "host/TbBotSayPure.h"

#include <cstdint>
#include <cstdio>
#include <string_view>

namespace pure = TortoiseBots::botsay::pure;

static int g_checks = 0;
static int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

// A say row is found by the qualifier the strategy's NextAction carries; a qualifier no row owns says nothing.
static void QualifiersMapToRows()
{
    pure::KindLines const* critical = pure::FindKind("critical health");
    CHECK(critical != nullptr);
    CHECK(critical && critical->kind == pure::SayKind::CriticalHealth);
    pure::KindLines const* lowHealth = pure::FindKind("low health");
    CHECK(lowHealth != nullptr);
    CHECK(lowHealth && lowHealth->kind == pure::SayKind::LowHealth);
    pure::KindLines const* lowMana = pure::FindKind("low mana");
    CHECK(lowMana != nullptr);
    CHECK(lowMana && lowMana->kind == pure::SayKind::LowMana);
    pure::KindLines const* aoe = pure::FindKind("aoe");
    CHECK(aoe != nullptr);
    CHECK(aoe && aoe->kind == pure::SayKind::Aoe);
    pure::KindLines const* lowAmmo = pure::FindKind("low ammo");
    CHECK(lowAmmo != nullptr);
    CHECK(lowAmmo && lowAmmo->kind == pure::SayKind::LowAmmo);
    pure::KindLines const* noAmmo = pure::FindKind("no ammo");
    CHECK(noAmmo != nullptr);
    CHECK(noAmmo && noAmmo->kind == pure::SayKind::NoAmmo);
    CHECK(pure::FindKind("") == nullptr);
    CHECK(pure::FindKind("suggest what to do") == nullptr);
}

// Every row has three catalog keys; a pick wraps instead of reading past the row, so a caller's random number can be
// any value.
static void PicksWrapInsideTheRow()
{
    pure::KindLines const* critical = pure::FindKind("critical health");
    CHECK(critical && critical->count == 3);
    if (!critical)
        return;
    CHECK(std::string_view(pure::PickLine(*critical, 0)) == "tb_say_critical_health_1");
    CHECK(std::string_view(pure::PickLine(*critical, 1)) == "tb_say_critical_health_2");
    CHECK(std::string_view(pure::PickLine(*critical, 2)) == "tb_say_critical_health_3");
    CHECK(std::string_view(pure::PickLine(*critical, 3)) == "tb_say_critical_health_1");
    CHECK(std::string_view(pure::PickLine(*critical, 5)) == "tb_say_critical_health_3");

    CHECK(std::string_view(pure::PickLine(*pure::FindKind("no ammo"), 0)) == "tb_say_no_ammo_1");
}

// The value stores when the bot last said any line; a bot says another line (for the same or a different condition)
// only after the repeat window. The default "never said" stamp is old enough to pass at once.
static void RepeatWindowIsThirtySeconds()
{
    CHECK(pure::MaySay(-120, 0));
    CHECK(pure::MaySay(0, 29) == false);
    CHECK(pure::MaySay(0, 30));
    CHECK(pure::MaySay(0, 31));
    CHECK(pure::MaySay(10, 39) == false);
    CHECK(pure::MaySay(10, 40));
    CHECK(pure::kRepeatSeconds == 30);

    // Two distinct conditions on the same bot share one stamp: critical health at t=100 blocks low mana until t=130.
    std::int64_t botLastSaid = -120;
    CHECK(pure::MaySay(botLastSaid, 100));
    botLastSaid = 100;
    CHECK(pure::MaySay(botLastSaid, 105) == false);
    CHECK(pure::MaySay(botLastSaid, 129) == false);
    CHECK(pure::MaySay(botLastSaid, 130));
}

// The four rows the strategy creates are exactly the four the pure table knows: no row can name a line the host cannot
// find, and no catalog row is left unreachable.
static void TableCoversEveryRow()
{
    CHECK(pure::kSayKindCount == 6);
    for (std::size_t i = 0; i < pure::kSayKindCount; ++i)
    {
        pure::KindLines const& row = pure::kKinds[i];
        CHECK(row.qualifier != nullptr && row.qualifier[0] != '\0');
        CHECK(row.lines != nullptr);
        CHECK(row.count == 3);
        CHECK(pure::FindKind(row.qualifier) == &row);
        for (std::size_t n = 0; n < row.count; ++n)
            CHECK(row.lines[n] != nullptr && row.lines[n][0] != '\0');
    }
}

int main()
{
    QualifiersMapToRows();
    PicksWrapInsideTheRow();
    RepeatWindowIsThirtySeconds();
    TableCoversEveryRow();

    if (g_fail == 0)
        std::printf("test_bot_say_pure: %d checks passed\n", g_checks);
    else
        std::printf("test_bot_say_pure: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
