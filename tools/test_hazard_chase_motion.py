"""Execute the production hazard-chase branch against the core motion contract."""
import pathlib
import shutil
import subprocess
import tempfile
import unittest


class HazardChaseMotionTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "g++ unavailable")
    def test_next_motion_update_after_hazard_spline(self):
        root = pathlib.Path(__file__).resolve().parents[1]
        source = (root / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
        start = source.index("bool MovementAction::ChaseTo(")
        start = source.index("bool const hazardPath = GeneratePathAvoidingHazards(path);", start)
        start = source.index("if (hazardPath)\n", start)
        start = source.index("{", start) + 1
        end = source.index("return true;", start) + len("return true;")
        branch = source[start:end]
        harness = r'''
#include <cassert>
#include <string>
#include <vector>
using uint32 = unsigned;
namespace G3D { struct Vector3 {}; }
constexpr int MOVE_RUN = 0;
constexpr int MOTION_SLOT_DEFAULT = 0;
struct MotionMaster {
    // d94947b: full Clear removes idle too; MoveIdle restores it.
    // UpdateMotion checks !empty() before its deferred-cleanup fallback.
    // F core: the default generator (_defaultGenerator) and the active stack (_generators) are
    // separate slots: Clear() empties the active stack, Clear(MOTION_SLOT_DEFAULT) drops the
    // default generator, MoveIdle adds the idle one back (MotionMaster::DirectClear*).
    bool defaultGenerator = true;
    std::vector<int> generators{1};  // the active stack: the chase generator
    void Clear() {
        generators.clear();
    }
    void Clear(int slot) {
        assert(slot == MOTION_SLOT_DEFAULT);
        defaultGenerator = false;
    }
    void MoveIdle() {
        defaultGenerator = true;
    }
    void UpdateMotion(unsigned) { assert(defaultGenerator || !generators.empty()); }
};
struct Transport { unsigned GetGUIDLow() const { return 1; } };
struct Unit {
    MotionMaster motion;
    bool launchSucceeds = true, moving = false;
    Transport* GetTransport() { return nullptr; }
    std::string GetName() const { return "fixture"; }
    bool IsStopped() const { return !moving; }
    float GetSpeed(int) const { return 7; }
};
using GenericTransport = Transport;
// The both-core helpers of ai/cmangos-compat-unported.h and TbEngineGlue.h (T bodies, same text).
inline GenericTransport* TransportOfCompat(Unit* unit) { return unit->GetTransport(); }
template <class Init>
inline void SplineSetTransportCompat(Init& init, GenericTransport* transport) { init.SetTransport(transport->GetGUIDLow()); }
struct WorldPosition {
    float GetPathLength(const std::vector<WorldPosition>&) const { return 10; }
    std::vector<G3D::Vector3> toPointsArray(const std::vector<WorldPosition>& path) const {
        return std::vector<G3D::Vector3>(path.size());
    }
};
namespace Movement {
struct MoveSplineInit {
    Unit& unit;
    MoveSplineInit(Unit* unit) : unit(*unit) {}
    void MovebyPath(const std::vector<G3D::Vector3>&) {}
    void SetTransport(unsigned) {}
    int Launch() {
        // Core spline launch changes the spline, not the generator stack.
        unit.moving = unit.launchSucceeds;
        return unit.launchSucceeds ? 100 : 0;
    }
};
}
// The both-core helpers (ai/cmangos-compat-r4a.h): on Turtle each is the old call, so the mock forwards to the old mock call.
inline void MotionClearCompat(MotionMaster& mm, bool /*reset*/, bool all) { mm.Clear(); if (all) mm.Clear(MOTION_SLOT_DEFAULT); }
using MoveSplineInitCompat = Movement::MoveSplineInit;
inline const char* CStrCompat(const char* text) { return text; }
struct Log { template<class... T> void outDetail(const char*, T...) {} } sLog;
struct MovementAction {
    Unit* bot;
    bool waited = false;
    void WaitForReach(float) { waited = true; }
    bool ExecuteHazardBranch(Unit* obj) {
        MotionMaster& mm = bot->motion;
        WorldPosition botPosition;
        std::vector<WorldPosition> path(3);
        const float distanceToTarget = 20;
        [[maybe_unused]] auto traceChase = [](const char*, int) {};
'''
        harness += branch + r'''
    }
};
int main() {
    for (bool succeeds : {true, false}) {
        for (bool idleOnly : {true, false}) {
            Unit bot, target;
            bot.launchSucceeds = succeeds;
            if (idleOnly) bot.motion.generators.clear();  // idle only: no active chase generator
            MovementAction action{&bot};
            assert(action.ExecuteHazardBranch(&target));
            assert(action.waited);
            assert(bot.moving == succeeds);
            // The previous chase generator is gone: the hazard branch replaced the move with a raw spline.
            assert(bot.motion.generators.empty());
            // MoveIdle restored the default generator, so the next core tick is not empty.
            assert(bot.motion.defaultGenerator);
            // This is the next core movement tick, after ChaseTo returned.
            bot.motion.UpdateMotion(50);
            assert(bot.motion.generators.empty());
            assert(bot.motion.defaultGenerator);
        }
    }
}
'''
        with tempfile.TemporaryDirectory(prefix="hazard-chase-") as folder:
            cpp = pathlib.Path(folder) / "test.cpp"
            exe = pathlib.Path(folder) / "test"
            cpp.write_text(harness)
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    unittest.main()
