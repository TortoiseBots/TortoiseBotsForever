#include <cassert>
#include <cmath>
#include <string>
#include "../ai/playerbot/policy/rpg/CampSpotLoaderPolicy.h"

using namespace TortoiseBots;

int main()
{
    // Maps: the two open-world continents only.
    assert(IsCampSpotMapAllowed(0));
    assert(IsCampSpotMapAllowed(1));
    assert(!IsCampSpotMapAllowed(2));
    assert(!IsCampSpotMapAllowed(30));

    // Coordinates: finite and inside the world.
    assert(IsCampSpotCoordinateValid(0.0f, 0.0f, 0.0f));
    assert(IsCampSpotCoordinateValid(-5392.28f, 318.97f, 395.15f));
    assert(!IsCampSpotCoordinateValid(NAN, 0.0f, 0.0f));
    assert(!IsCampSpotCoordinateValid(0.0f, INFINITY, 0.0f));
    assert(!IsCampSpotCoordinateValid(40000.0f, 0.0f, 0.0f));
    assert(!IsCampSpotCoordinateValid(0.0f, 0.0f, -20000.0f));

    // Names: present, at most 100 characters.
    assert(IsCampSpotNameValid("Camp"));
    assert(IsCampSpotNameValid(std::string(100, 'x')));
    assert(!IsCampSpotNameValid(""));
    assert(!IsCampSpotNameValid(std::string(101, 'x')));

    // One row, one problem.
    assert(ValidateCampSpotRow(0, -5392.28f, 318.97f, 395.15f, 1, "Brewnall Village Outskirts",
        "Edge of Brewnall Village camp") == CampSpotRowProblem::None);
    assert(ValidateCampSpotRow(2, 0.0f, 0.0f, 0.0f, 1, "Camp", "") == CampSpotRowProblem::MapNotAllowed);
    assert(ValidateCampSpotRow(0, NAN, 0.0f, 0.0f, 1, "Camp", "") == CampSpotRowProblem::CoordinateInvalid);
    assert(ValidateCampSpotRow(0, 0.0f, 0.0f, 0.0f, 0, "Camp", "") == CampSpotRowProblem::ZoneMissing);
    assert(ValidateCampSpotRow(0, 0.0f, 0.0f, 0.0f, 1, "", "") == CampSpotRowProblem::NameMissing);
    assert(ValidateCampSpotRow(0, 0.0f, 0.0f, 0.0f, 1, std::string(101, 'x'), "") ==
        CampSpotRowProblem::NameTooLong);
    assert(ValidateCampSpotRow(0, 0.0f, 0.0f, 0.0f, 1, "Camp", std::string(256, 'x')) ==
        CampSpotRowProblem::NoteTooLong);

    // The floor: the stored height must be the ground, within 2 yd.
    assert(IsCampSpotFloorOnSpot(10.0f, 10.0f));
    assert(IsCampSpotFloorOnSpot(10.0f, 12.0f));
    assert(IsCampSpotFloorOnSpot(10.0f, 8.0f));
    assert(!IsCampSpotFloorOnSpot(10.0f, 12.01f));
    assert(!IsCampSpotFloorOnSpot(10.0f, -200000.0f));

    // The approach ring: each sample stays within the camp's slope limit.
    assert(IsCampSpotApproachStepOk(10.0f, 10.0f));
    assert(IsCampSpotApproachStepOk(10.0f, 12.9f));
    assert(IsCampSpotApproachStepOk(10.0f, 7.1f));
    assert(!IsCampSpotApproachStepOk(10.0f, 13.1f));
    assert(!IsCampSpotApproachStepOk(10.0f, -200000.0f));

    // Spacing: 50 yd is the nearest another spot may be.
    assert(IsCampSpotSpacingOk(50.0f));
    assert(IsCampSpotSpacingOk(120.0f));
    assert(!IsCampSpotSpacingOk(49.9f));

    // Default name for a GameMaster spot added without one.
    assert(FormatDefaultCampSpotName("Westfall") == "Westfall camp");
    assert(FormatDefaultCampSpotName("") == "Camp");
    assert(FormatDefaultCampSpotName(std::string(120, 'x')).size() == CAMP_SPOT_NAME_MAX_LEN);

    return 0;
}
