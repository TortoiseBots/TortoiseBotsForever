#include "../ai/playerbot/strategy/generic/OffSpecPolicy.h"
#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(cond) do { if (!(cond)) { std::printf("FAILED: %s (line %d)\n", #cond, __LINE__); std::exit(1); } } while (0)

namespace
{
// The strategy the default kit adds, "" for none.
std::string Kit(std::uint8_t classId, int specTab, bool tankRole, bool offSpecEnabled)
{
    char const* const strategy = ai::DefaultOffSpecStrategy(classId, specTab, tankRole, offSpecEnabled);
    return strategy ? strategy : "";
}
}

int main()
{
    CHECK(ai::ClassHasOffSpec(2));
    CHECK(ai::ClassHasOffSpec(5));
    CHECK(ai::ClassHasOffSpec(7));
    CHECK(ai::ClassHasOffSpec(11));
    for (std::uint8_t cls : { 1, 3, 4, 8, 9 })
        CHECK(!ai::ClassHasOffSpec(cls));

    // Healer specs nuke when the group is stable.
    CHECK(Kit(ai::ClassPriest, 0, false, true) == "offdps");   // discipline
    CHECK(Kit(ai::ClassPriest, 1, false, true) == "offdps");   // holy
    CHECK(Kit(ai::ClassShaman, 2, false, true) == "offdps");   // restoration
    CHECK(Kit(ai::ClassPaladin, 0, false, true) == "offdps");  // holy
    CHECK(Kit(ai::ClassDruid, 2, false, true) == "offdps");    // restoration

    // Damage specs throw an emergency heal.
    CHECK(Kit(ai::ClassPriest, 2, false, true) == "offheal");  // shadow
    CHECK(Kit(ai::ClassShaman, 0, false, true) == "offheal");  // elemental
    CHECK(Kit(ai::ClassShaman, 1, false, true) == "offheal");  // enhancement
    CHECK(Kit(ai::ClassPaladin, 2, false, true) == "offheal"); // retribution
    CHECK(Kit(ai::ClassDruid, 0, false, true) == "offheal");   // balance
    CHECK(Kit(ai::ClassDruid, 1, false, true) == "offheal");   // feral cat

    // Tanks get neither: protection paladin, and the feral bear.
    CHECK(Kit(ai::ClassPaladin, 1, true, true).empty());
    CHECK(Kit(ai::ClassPaladin, 1, false, true).empty());
    CHECK(Kit(ai::ClassDruid, 1, true, true).empty());

    // Only the four hybrid classes have off-spec strategies.
    for (std::uint8_t cls : { 1, 3, 4, 8, 9 })
        for (int tab = 0; tab < 3; ++tab)
            CHECK(Kit(cls, tab, false, true).empty());

    // AiPlayerbot.EnableOffSpecStrategies = 0: no class, spec or role gets a kit.
    for (std::uint8_t cls : { std::uint8_t(2), std::uint8_t(5), std::uint8_t(7), std::uint8_t(11) })
        for (int tab = 0; tab < 3; ++tab)
            for (bool tank : { false, true })
                CHECK(Kit(cls, tab, tank, false).empty());

    CHECK(ai::OffSpecChangeForRole(5, 2, true) == "+offdps,-offheal");
    CHECK(ai::OffSpecChangeForRole(5, 4, true) == "+offheal,-offdps");
    CHECK(ai::OffSpecChangeForRole(11, 1, true) == "-offheal,-offdps");
    CHECK(ai::OffSpecChangeForRole(2, 1, true) == "-offheal,-offdps");
    CHECK(ai::OffSpecChangeForRole(7, 2, false) == "-offheal,-offdps");
    CHECK(ai::OffSpecChangeForRole(7, 4, false) == "-offheal,-offdps");
    CHECK(ai::OffSpecChangeForRole(1, 4, true).empty());
    CHECK(ai::OffSpecChangeForRole(8, 4, true).empty());

    std::printf("test_off_spec_policy: OK\n");
    return 0;
}
