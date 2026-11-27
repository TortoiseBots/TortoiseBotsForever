#include "../ai/playerbot/DragonFlankPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

static float Normalized(float angle)
{
    const float kTwoPi = 6.2831853072f;
    while (angle < 0.0f)
        angle += kTwoPi;
    while (angle >= kTwoPi)
        angle -= kTwoPi;
    return angle;
}

static bool Near(float a, float b)
{
    float const diff = Normalized(b - a);
    return diff < 0.001f || 6.2831853072f - diff < 0.001f;
}

int main()
{
    std::cout << "Starting TortoiseBots dragon flank policy tests...\n";

    // The candidates are the two sides of the facing axis and nothing else:
    // the near side first, the far side second, and never the front or the
    // tail (the cones the step exists to leave).
    DragonFlankPoint points[kDragonFlankPointCount];
    CHECK(kDragonFlankPointCount == 2);
    DragonFlankPoints(0.0f, 1.0f, points);
    CHECK(points[0].nearSide && !points[1].nearSide);
    CHECK(Near(points[0].angle, 1.5707963268f));
    CHECK(Near(points[1].angle, -1.5707963268f));
    CHECK(!Near(points[0].angle, 0.0f) && !Near(points[1].angle, 0.0f));
    CHECK(!Near(points[0].angle, 3.1415926536f) && !Near(points[1].angle, 3.1415926536f));
    std::cout << "  [PASS] the candidates are the near and far sides\n";

    // A bot standing on the other side picks that side first.
    DragonFlankPoints(0.0f, -1.0f, points);
    CHECK(Near(points[0].angle, -1.5707963268f));
    CHECK(Near(points[1].angle, 1.5707963268f));
    std::cout << "  [PASS] the nearer side comes first\n";

    // Production orientations are in [0, 2PI), so the side is the sign
    // of the signed delta folded into [-PI, PI]. A bot just clockwise of a
    // north-facing dragon (2PI - 1, i.e. about -1 rad) stands on the minus
    // side, not the plus side the raw subtraction reports.
    DragonFlankPoints(0.0f, 6.2831853072f - 1.0f, points);
    CHECK(points[0].nearSide && !points[1].nearSide);
    CHECK(Near(points[0].angle, -1.5707963268f));
    CHECK(Near(points[1].angle, 1.5707963268f));

    // The same seam across north: facing 2PI - 0.1 and a bot at 0.1 is
    // 0.2 rad counter-clockwise from the facing, so the plus side is nearer.
    DragonFlankPoints(6.2831853072f - 0.1f, 0.1f, points);
    CHECK(points[0].nearSide && !points[1].nearSide);
    CHECK(Near(points[0].angle, 6.2831853072f - 0.1f + 1.5707963268f));
    CHECK(Near(points[1].angle, 6.2831853072f - 0.1f - 1.5707963268f));
    std::cout << "  [PASS] the wrapped 0/2PI seam keeps the nearer side first\n";

    // Facing anywhere: both candidates stay 90 degrees off the facing axis,
    // one on each side of it.
    for (float facing = -3.0f; facing <= 3.0f; facing += 0.5f)
    {
        for (float toBot = -3.0f; toBot <= 3.0f; toBot += 0.5f)
        {
            DragonFlankPoints(facing, toBot, points);
            CHECK(Near(points[0].angle - facing, 1.5707963268f) ||
                Near(points[0].angle - facing, -1.5707963268f));
            CHECK(Near(points[1].angle - facing, 1.5707963268f) ||
                Near(points[1].angle - facing, -1.5707963268f));
            CHECK(Near(points[1].angle - points[0].angle, 3.1415926536f));
        }
    }
    std::cout << "  [PASS] both candidates stay 90 degrees off the facing axis\n";

    // A blocked side is skipped for the other side; both blocked means no
    // point (the bot holds), never the tail or the front.
    CHECK(PickDragonFlankPoint(points, [](const DragonFlankPoint&) { return false; }) == -1);
    CHECK(PickDragonFlankPoint(points, [](const DragonFlankPoint& point) { return !point.nearSide; }) == 1);
    CHECK(PickDragonFlankPoint(points, [](const DragonFlankPoint& point) { return point.nearSide; }) == 0);
    std::cout << "  [PASS] a blocked side falls back to the other side only\n";

    // The far side is not checked at all when the near side is taken, so a
    // flank step normally costs one point's LOS and path check.
    int checked = 0;
    CHECK(PickDragonFlankPoint(points, [&checked](const DragonFlankPoint& point)
    {
        ++checked;
        return point.nearSide;
    }) == 0);
    CHECK(checked == 1);
    std::cout << "  [PASS] the far side is unchecked when the near side is taken\n";

    // The danger cones the flank exists to leave: a bot in the front 90
    // degree breath arc or the rear 60 degree tail arc must flank; a bot on
    // either side is already clear and must not take a step.
    const float kPi = 3.1415926536f;
    CHECK(InDragonDangerCone(0.0f, 0.0f));            // straight ahead
    CHECK(InDragonDangerCone(0.0f, kPi / 8.0f));      // +22.5 degrees, in the front cone
    CHECK(InDragonDangerCone(0.0f, -kPi / 8.0f));
    CHECK(InDragonDangerCone(0.0f, kPi * 2.0f - kPi / 8.0f)); // wrapped behind the seam
    CHECK(InDragonDangerCone(0.0f, kPi));             // exactly behind: the tail cone
    CHECK(InDragonDangerCone(0.0f, kPi - kPi / 8.0f));
    CHECK(!InDragonDangerCone(0.0f, kPi / 2.0f));     // the flank
    CHECK(!InDragonDangerCone(0.0f, -kPi / 2.0f));
    CHECK(!InDragonDangerCone(0.0f, kPi / 4.0f + 0.001f)); // just outside the front cone
    CHECK(!InDragonDangerCone(0.0f, kPi - kPi / 6.0f - 0.001f)); // just outside the tail cone
    // Facing is arbitrary: the arc follows the dragon, not the world axes.
    CHECK(InDragonDangerCone(1.0f, 1.0f));
    CHECK(!InDragonDangerCone(1.0f, 1.0f + kPi / 2.0f));
    std::cout << "  [PASS] the front breath and rear tail cones fire, the flanks do not\n";

    // Ordinary five-man dungeon and open-world dragonkin never trigger raid flank,
    // even when a ranged bot stands directly in the front or tail cone.
    CHECK(!ShouldDragonFlank(false, true, true, false, true, false, 15.0f, 36.0f, 0.0f, 0.0f));
    CHECK(!ShouldDragonFlank(false, true, true, false, true, false, 15.0f, 36.0f, 0.0f, kPi));
    // On a raid map, living dragonkin within range in the danger cones trigger for non-tanks and off-tanks.
    CHECK(ShouldDragonFlank(true, true, true, false, true, false, 15.0f, 36.0f, 0.0f, 0.0f));
    CHECK(ShouldDragonFlank(true, true, true, true, true, false, 15.0f, 36.0f, 0.0f, kPi));
    // Head-holding tank, tank with unengaged target, non-dragonkin, out-of-range, and flank positions stay put.
    CHECK(!ShouldDragonFlank(true, true, true, true, true, true, 5.0f, 36.0f, 0.0f, 0.0f));
    CHECK(!ShouldDragonFlank(true, true, true, true, false, false, 5.0f, 36.0f, 0.0f, 0.0f));
    CHECK(!ShouldDragonFlank(true, true, false, false, true, false, 15.0f, 36.0f, 0.0f, 0.0f));
    CHECK(!ShouldDragonFlank(true, true, true, false, true, false, 37.0f, 36.0f, 0.0f, 0.0f));
    CHECK(!ShouldDragonFlank(true, true, true, false, true, false, 15.0f, 36.0f, 0.0f, kPi / 2.0f));
    std::cout << "  [PASS] five-man dragonkin stay excluded while raid dragonkin flank\n";

    std::cout << "TortoiseBots dragon flank policy tests passed.\n";
    return 0;
}
