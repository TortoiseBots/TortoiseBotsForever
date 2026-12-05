// Feed the shipped event stand INSERT fields (through slots), one row per line.
#include "../../ai/playerbot/BossStandPolicy.h"
#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(x) do { if (!(x)) { std::cerr << "failed line " << __LINE__ << '\n'; std::exit(1); } } while (0)

int main()
{
    ai::BossStandTable table;
    ai::BossStandRow row;
    std::string role;
    unsigned side, seq, slots;
    unsigned count = 0;
    while (std::cin >> row.map >> row.bossEntry >> row.anchor >> row.anchorX >> row.anchorY >> row.anchorR
                    >> role >> side >> seq >> row.x >> row.y >> row.z >> slots)
    {
        CHECK(side <= 1 && seq <= 255 && slots == 1);
        row.role = ai::ParseStandRole(role);
        row.side = static_cast<std::uint8_t>(side);
        row.seq = static_cast<std::uint8_t>(seq);
        row.slots = static_cast<std::uint8_t>(slots);
        CHECK(table.Add(row));
        CHECK(!table.Add(row));
        ++count;
    }
    CHECK(std::cin.eof() && count == 8);
    table.Seal();
    CHECK(table.Refused().empty() && table.Size() == 8);
    for (unsigned boss : {10808u, 10439u})
    {
        auto const* rows = table.Rows(329, boss);
        CHECK(rows && rows->size() == 4);
        for (auto const& point : *rows)
        {
            auto active = ai::ActiveStandPoints(*rows, point.role, point.anchorX, point.anchorY, 0,
                                                [](unsigned) { return false; });
            CHECK(active.size() == 1);
            CHECK(ai::ActiveStandPoints(*rows, point.role, point.anchorX + 3.125f, point.anchorY, 0,
                                       [](unsigned) { return false; }).empty());
            float x, y;
            ai::stand_detail::SlotPosition(point, 0, x, y);
            CHECK(x == point.x && y == point.y);
        }
    }
    CHECK(!ai::StandSeatHolds(ai::StandRole::Melee, false));
    std::cout << "8 event stand rows: PASS\n";
}
