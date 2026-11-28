// Standalone test for the pool-bag picker.
//
//   g++ -std=c++17 -Wall -Wextra tools/test_pool_bag_policy.cpp -o /tmp/test_pool_bag_policy

#include "../runtime/PoolBagPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace TortoiseBots::poolbags;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static Candidate Plain(std::uint32_t id, std::uint32_t slots, std::uint32_t req = 0,
    std::uint32_t ilvl = 1, std::uint32_t quality = 1)
{
    return Candidate{ id, slots, req, ilvl, quality, 0 };
}

static Candidate Ammo(std::uint32_t id, std::uint32_t slots, std::uint32_t subClass,
    std::uint32_t req = 0, std::uint32_t ilvl = 1, std::uint32_t quality = 1)
{
    return Candidate{ id, slots, req, ilvl, quality, static_cast<std::uint8_t>(subClass) };
}

int main()
{
    // Plain-bag ladder: 16 baseline, 18 at 40, 20 at 60.
    CHECK(PlainBagTargetSlots(1) == 16);
    CHECK(PlainBagTargetSlots(39) == 16);
    CHECK(PlainBagTargetSlots(40) == 18);
    CHECK(PlainBagTargetSlots(59) == 18);
    CHECK(PlainBagTargetSlots(60) == 20);

    std::vector<Candidate> plain = {
        Plain(100, 16, 0, 55, 2),
        Plain(101, 18, 0, 55, 2),
        Plain(102, 20, 0, 62, 3),
        Plain(103, 48, 0, 30, 1),   // an oversized hotfix row is not a general bag
        Plain(104, 16, 45, 60, 2),  // level-gated: not for a level-39 bot
    };
    CHECK(PickPlainBag(1, plain)->itemId == 100);   // exact 16, not 18/20/48
    CHECK(PickPlainBag(39, plain)->itemId == 100);  // 18 is still gated at 40
    CHECK(PickPlainBag(40, plain)->itemId == 101);  // exact 18, not 20/48
    CHECK(PickPlainBag(60, plain)->itemId == 102);  // exact 20, not 48

    // A higher-tier bag with a required level waits for that level.
    std::vector<Candidate> gated = { Plain(110, 16, 0, 55, 2), Plain(111, 16, 30, 60, 3) };
    CHECK(PickPlainBag(1, gated)->itemId == 110);
    CHECK(PickPlainBag(30, gated)->itemId == 111);

    // No exact tier: the smallest larger bag is the upgrade.
    std::vector<Candidate> noEighteen = { Plain(200, 16), Plain(201, 20), Plain(202, 48) };
    CHECK(PickPlainBag(40, noEighteen)->itemId == 201);

    // No candidate below the cap: nothing picked, never the oversized row.
    std::vector<Candidate> onlyOversized = { Plain(300, 48) };
    CHECK(PickPlainBag(60, onlyOversized) == nullptr);
    CHECK(PickPlainBag(60, {}) == nullptr);

    // Same size: item level, then quality, then the lower item id.
    std::vector<Candidate> ties = { Plain(402, 16, 0, 55, 2), Plain(401, 16, 0, 60, 1),
        Plain(403, 16, 0, 60, 3), Plain(404, 16, 0, 60, 3) };
    CHECK(PickPlainBag(1, ties)->itemId == 403);

    // Ammo family comes from the weapon, then the loaded ammo.
    CHECK(WantedAmmoBagKind(true, kWeaponSubclassBow, false, 0) == AmmoBagKind::Quiver);
    CHECK(WantedAmmoBagKind(true, kWeaponSubclassCrossbow, true, kProjectileSubclassBullet) == AmmoBagKind::Quiver);
    CHECK(WantedAmmoBagKind(true, kWeaponSubclassGun, true, kProjectileSubclassArrow) == AmmoBagKind::Pouch);
    CHECK(WantedAmmoBagKind(true, 16, true, kProjectileSubclassArrow) == AmmoBagKind::None); // thrown
    CHECK(WantedAmmoBagKind(false, 0, true, kProjectileSubclassArrow) == AmmoBagKind::Quiver);
    CHECK(WantedAmmoBagKind(false, 0, true, kProjectileSubclassBullet) == AmmoBagKind::Pouch);
    CHECK(WantedAmmoBagKind(false, 0, false, 0) == AmmoBagKind::None);

    std::vector<Candidate> ammo = {
        Ammo(500, 6, kQuiverSubclass, 1, 1, 1),
        Ammo(501, 10, kQuiverSubclass, 10, 15, 1),
        Ammo(502, 16, kQuiverSubclass, 40, 45, 2),
        Ammo(503, 18, kQuiverSubclass, 60, 75, 4),
        Ammo(510, 6, kAmmoPouchSubclass, 1, 1, 1),
        Ammo(511, 16, kAmmoPouchSubclass, 40, 45, 2),
        Ammo(512, 16, kAmmoPouchSubclass, 55, 60, 3),
    };
    CHECK(PickAmmoBag(1, AmmoBagKind::Quiver, ammo)->itemId == 500);
    CHECK(PickAmmoBag(9, AmmoBagKind::Quiver, ammo)->itemId == 500);
    CHECK(PickAmmoBag(10, AmmoBagKind::Quiver, ammo)->itemId == 501);
    CHECK(PickAmmoBag(40, AmmoBagKind::Quiver, ammo)->itemId == 502);
    CHECK(PickAmmoBag(55, AmmoBagKind::Quiver, ammo)->itemId == 502); // 18 still gated at 60
    CHECK(PickAmmoBag(60, AmmoBagKind::Quiver, ammo)->itemId == 503);
    CHECK(PickAmmoBag(40, AmmoBagKind::Pouch, ammo)->itemId == 511);
    CHECK(PickAmmoBag(55, AmmoBagKind::Pouch, ammo)->itemId == 512); // higher item level at 16
    CHECK(PickAmmoBag(60, AmmoBagKind::Pouch, ammo)->itemId == 512);
    CHECK(PickAmmoBag(1, AmmoBagKind::None, ammo) == nullptr);

    // A weapon-family change replaces even a larger wrong-family bag.
    Candidate const quiver = Ammo(602, 6, kQuiverSubclass, 1, 1, 1);
    CHECK(AmmoBagIsUpgrade(kAmmoPouchSubclass, 10, 99, 4, quiver));
    CHECK(!AmmoBagIsUpgrade(kAmmoPouchSubclass, 10, 99, 4, Ammo(607, 10, kAmmoPouchSubclass, 30, 35, 2)));
    // Same family: bigger, then higher item level, then quality.
    Candidate const q16 = Ammo(603, 16, kQuiverSubclass, 40, 45, 2);
    Candidate const q16Better = Ammo(604, 16, kQuiverSubclass, 55, 60, 3);
    Candidate const q18 = Ammo(605, 18, kQuiverSubclass, 60, 75, 4);
    Candidate const q10 = Ammo(606, 10, kQuiverSubclass, 10, 15, 1);
    CHECK(AmmoBagIsUpgrade(kQuiverSubclass, 10, 45, 2, q16));
    CHECK(AmmoBagIsUpgrade(kQuiverSubclass, 16, 45, 2, q16Better));
    CHECK(AmmoBagIsUpgrade(kQuiverSubclass, 16, 60, 3, q18));
    CHECK(!AmmoBagIsUpgrade(kQuiverSubclass, 16, 45, 2, q10));
    CHECK(!AmmoBagIsUpgrade(kQuiverSubclass, 16, 60, 3, q16Better));

    CHECK(PlainBagNeedsUpgrade(10, 16));
    CHECK(PlainBagNeedsUpgrade(16, 18));
    CHECK(!PlainBagNeedsUpgrade(16, 16));
    CHECK(!PlainBagNeedsUpgrade(20, 18));

    std::printf("pool bag policy: %d checks passed\n", checks);
    return 0;
}
