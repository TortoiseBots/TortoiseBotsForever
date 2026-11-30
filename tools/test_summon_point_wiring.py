"""The summon point is checked by behavior/SummonPointPolicy.h through behavior/SummonSpotPure.h in the service call site.

The old code read the z that WorldObject::UpdateGroundPositionZ leaves alone when no floor is found as "no drop", and the
open-air line of sight passed, so a point over a pit was taken (Wailing Caverns, the Serpentis foot, 47 yd). The service now
asks the map for the floor itself and only uses a point the policy calls safe.

The module cannot be compiled outside the core tree, so this test pins the source shape instead.
Run: python3 -m unittest tools/test_summon_point_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SERVICE = (ROOT / "forever/src/host/TbHostSummon.cpp").read_text()
POINT = (ROOT / "behavior/SummonPointPolicy.h").read_text()


class SummonPointWiringTest(unittest.TestCase):
    def test_the_service_walks_the_ring_through_the_policy(self):
        self.assertIn('#include "behavior/SummonPointPolicy.h"', SERVICE)
        self.assertIn('#include "behavior/SummonSpotPure.h"', SERVICE)
        self.assertIn("SummonSpotBeside(", SERVICE)
        self.assertIn("SummonPointIsSafe(groundFound, originZ, z,", (ROOT / "behavior/SummonSpotPure.h").read_text())

    def test_the_probe_asks_the_map_for_the_floor(self):
        self.assertIn("GetMapHeight(", SERVICE)
        self.assertIn("ground <= INVALID_HEIGHT", SERVICE)
        self.assertIn("IsWithinLOS(", SERVICE)

    def test_ground_position_z_helper_is_not_the_walk(self):
        self.assertNotIn("UpdateGroundPositionZ(", SERVICE)
        self.assertIn("groundFound && std::fabs(groundZ - originZ) <= maxDrop && inLos", POINT)


if __name__ == "__main__":
    unittest.main()
