#include <cassert>
#include <cmath>
#include <string>
#include <vector>
#include "../ai/playerbot/policy/rpg/CampPolicy.h"

using namespace TortoiseBots;

int main()
{
    // Capital zones blocked
    assert(IsCampBlockedZone(1519));
    assert(IsCampBlockedZone(1637));
    assert(IsCampBlockedZone(1497));
    assert(IsCampBlockedZone(1537));
    assert(IsCampBlockedZone(1657));
    assert(IsCampBlockedZone(1638));
    assert(!IsCampBlockedZone(40));   // Westfall
    assert(!IsCampBlockedZone(33));   // Stranglethorn Vale

    // Time of day
    assert(IsCampNightHour(21));
    assert(IsCampNightHour(23));
    assert(IsCampNightHour(0));
    assert(IsCampNightHour(5));
    assert(!IsCampNightHour(6));
    assert(!IsCampNightHour(12));
    assert(!IsCampNightHour(20));
    assert(EffectiveCampChancePct(15, 30, false) == 15);
    assert(EffectiveCampChancePct(15, 30, true) == 30);

    // Eligibility: only autonomous free bots >= minLevel, outdoors/non-BG, no real player master/group/hire
    assert(IsBotEligibleForCamp(true, true, false, false, false, 10, 10, false, false));
    assert(!IsBotEligibleForCamp(false, true, false, false, false, 20, 10, false, false));
    assert(!IsBotEligibleForCamp(true, false, false, false, false, 20, 10, false, false));
    assert(!IsBotEligibleForCamp(true, true, true, false, false, 20, 10, false, false));
    assert(!IsBotEligibleForCamp(true, true, false, true, false, 20, 10, false, false));
    assert(!IsBotEligibleForCamp(true, true, false, false, true, 20, 10, false, false));
    assert(!IsBotEligibleForCamp(true, true, false, false, false, 9, 10, false, false));
    assert(!IsBotEligibleForCamp(true, true, false, false, false, 20, 10, true, false));
    assert(!IsBotEligibleForCamp(true, true, false, false, false, 20, 10, false, true));

    // Start decision: the campfire spell, the bot's own route and the spot's ground must all be fine.
    assert(ShouldStartCampAtSpot(true, false, true, true, false, true, false, 15, 0));
    assert(ShouldStartCampAtSpot(true, false, true, true, false, true, false, 15, 14));
    assert(!ShouldStartCampAtSpot(true, false, true, true, false, true, false, 15, 15));
    assert(!ShouldStartCampAtSpot(true, false, true, true, false, true, false, 0, 0));
    assert(ShouldStartCampAtSpot(true, false, true, true, false, true, false, 100, 0));
    assert(!ShouldStartCampAtSpot(true, true, true, true, false, true, false, 100, 0));   // camp nearby
    assert(!ShouldStartCampAtSpot(true, false, false, true, false, true, false, 100, 0)); // spell missing
    assert(!ShouldStartCampAtSpot(true, false, true, false, false, true, false, 100, 0)); // route missing
    assert(!ShouldStartCampAtSpot(true, false, true, true, true, true, false, 100, 0));   // in water
    assert(!ShouldStartCampAtSpot(true, false, true, true, false, false, false, 100, 0)); // indoors
    assert(!ShouldStartCampAtSpot(true, false, true, true, false, true, true, 100, 0));   // capital
    assert(!ShouldStartCampAtSpot(false, false, true, true, false, true, false, 100, 0)); // ineligible

    // Join decision
    assert(ShouldJoinExistingCamp(true, true, false, true, false, 10, 0));
    assert(ShouldJoinExistingCamp(true, true, false, true, false, 10, 9));
    assert(!ShouldJoinExistingCamp(true, true, false, true, false, 10, 10));
    assert(!ShouldJoinExistingCamp(true, false, false, true, false, 100, 0));
    assert(!ShouldJoinExistingCamp(true, true, true, true, false, 100, 0));
    assert(!ShouldJoinExistingCamp(true, true, false, false, false, 100, 0));
    assert(!ShouldJoinExistingCamp(true, true, false, true, true, 100, 0));
    assert(!ShouldJoinExistingCamp(false, true, false, true, false, 100, 0));

    // Join duration
    assert(ComputeJoinSitDurationMs(60, 180, 0) == 60000);
    assert(ComputeJoinSitDurationMs(60, 180, 120) == 180000);
    assert(ComputeJoinSitDurationMs(60, 180, 121) == 60000);
    assert(ComputeJoinSitDurationMs(90, 90, 7) == 90000);
    assert(ComputeJoinSitDurationMs(90, 80, 7) == 90000);

    // Seat geometry: the fire is the spot; the owner sits behind it facing across.
    CampPoint owner = ComputeOwnerSeatPoint(100.0f, 200.0f, 10.0f, 0.0f);
    assert(std::fabs(owner.x - 97.5f) < 0.001f);
    assert(std::fabs(owner.y - 200.0f) < 0.001f);
    assert(std::fabs(owner.z - 10.0f) < 0.001f);
    assert(std::fabs(owner.o - 0.0f) < 0.001f);

    CampPoint joiner = ComputeJoinerSeatPoint(100.0f, 200.0f, 10.0f, 0.0f);
    assert(std::fabs(joiner.x - 104.8f) < 0.001f);
    assert(std::fabs(joiner.y - 200.0f) < 0.001f);
    assert(std::fabs(joiner.o - 3.14159265f) < 0.001f);

    // Spell-cast wait (campfire)
    assert(EvaluateSpellCastWait(true, 0, CAMP_FIRE_CAST_TIMEOUT_MS) == CampCastWaitResult::Wait);
    assert(EvaluateSpellCastWait(true, CAMP_FIRE_CAST_TIMEOUT_MS - 1, CAMP_FIRE_CAST_TIMEOUT_MS) == CampCastWaitResult::Wait);
    assert(EvaluateSpellCastWait(false, 500, CAMP_FIRE_CAST_TIMEOUT_MS) == CampCastWaitResult::Complete);
    assert(EvaluateSpellCastWait(true, CAMP_FIRE_CAST_TIMEOUT_MS, CAMP_FIRE_CAST_TIMEOUT_MS) == CampCastWaitResult::Failed);

    // Emote rotation
    assert(NextCampEmoteStep(CampEmoteStep::SitEat, false, false) == CampEmoteStep::ClassFlavour);
    assert(NextCampEmoteStep(CampEmoteStep::SitEat, true, false) == CampEmoteStep::Cook);
    assert(NextCampEmoteStep(CampEmoteStep::Cook, true, false) == CampEmoteStep::ClassFlavour);
    assert(NextCampEmoteStep(CampEmoteStep::ClassFlavour, true, false) == CampEmoteStep::Dance);
    assert(NextCampEmoteStep(CampEmoteStep::Dance, true, false) == CampEmoteStep::SitEat);
    assert(NextCampEmoteStep(CampEmoteStep::SitEat, true, true) == CampEmoteStep::Sleep);
    assert(NextCampEmoteStep(CampEmoteStep::Sleep, true, true) == CampEmoteStep::Cook);
    assert(NextCampEmoteStep(CampEmoteStep::Cook, true, true) == CampEmoteStep::ClassFlavour);
    assert(NextCampEmoteStep(CampEmoteStep::ClassFlavour, true, true) == CampEmoteStep::SitEat);

    // Class flavour: a hurt bot bandages; hunter feeds a pet; unknown class does nothing
    assert(PickCampFlavourAction(1, 50, false, 0).spellId == 746);
    assert(PickCampFlavourAction(3, 100, true, 0).spellId == 6991);
    assert(PickCampFlavourAction(3, 100, true, 0).petRest);
    assert(PickCampFlavourAction(1, 100, false, 0).emoteId == 173);
    assert(PickCampFlavourAction(2, 100, false, 0).spellId == 19740);
    assert(PickCampFlavourAction(2, 100, false, 1).emoteId == 16);
    assert(PickCampFlavourAction(99, 100, false, 0).spellId == 0);

    // Greetings
    assert(!ShouldGreetPlayerAtCamp(1000, 900, 0, 200));
    assert(!ShouldGreetPlayerAtCamp(1000, 0, 900, 200));
    assert(ShouldGreetPlayerAtCamp(1200, 900, 0, 200));
    assert(ShouldGreetPlayerAtCamp(1000, 0, 0, 200));
    assert(!ShouldSayCampLine(0, 0));
    assert(ShouldSayCampLine(100, 99));
    assert(ShouldSayCampLine(15, 14));
    assert(!ShouldSayCampLine(15, 15));
    assert(std::string(PickCampGreetingLine(0)).size() > 0);
    assert(PickCampGreetingLine(0) == PickCampGreetingLine(5));

    // Rested experience: by default the camp's earned rest is discarded and the saved bonus comes back.
    assert(ShouldRestoreRestBonus(false, true));
    assert(!ShouldRestoreRestBonus(true, true));
    assert(!ShouldRestoreRestBonus(false, false));

    // Nearest spot
    std::vector<CampSpotCoord> spots = {
        {1, 0, 0.0f, 0.0f, 0.0f},      // origin
        {2, 0, 50.0f, 0.0f, 0.0f},     // 50 yd away (out of 40 yd range)
        {3, 0, 30.0f, 0.0f, 0.0f},     // 30 yd away
        {4, 0, 12.0f, 0.0f, 0.0f},     // 12 yd away (closest)
    };
    assert(PickNearestCampSpotIndex(0, 0.0f, 0.0f, 0.0f, 40.0f, spots) == 0);
    assert(PickNearestCampSpotIndex(0, 0.0f, 0.0f, 0.0f, 10.0f, spots) == 0);
    assert(PickNearestCampSpotIndex(0, 30.0f, 0.0f, 0.0f, 40.0f, spots) == 2);
    assert(PickNearestCampSpotIndex(0, 95.0f, 100.0f, 10.0f, 40.0f, spots) == -1);
    assert(PickNearestCampSpotIndex(1, 0.0f, 0.0f, 0.0f, 40.0f, spots) == -1);

    // Movement arrival & 15s timeout
    assert(!HasCampMoveTimedOut(0, CAMP_MOVE_TIMEOUT_MS));
    assert(!HasCampMoveTimedOut(CAMP_MOVE_TIMEOUT_MS - 1, CAMP_MOVE_TIMEOUT_MS));
    assert(HasCampMoveTimedOut(CAMP_MOVE_TIMEOUT_MS, CAMP_MOVE_TIMEOUT_MS));
    assert(ShouldFinishCampMove(1.4f, CAMP_ARRIVAL_RANGE_YD, 500, CAMP_MOVE_TIMEOUT_MS));
    assert(!ShouldFinishCampMove(3.0f, CAMP_ARRIVAL_RANGE_YD, 14999, CAMP_MOVE_TIMEOUT_MS));
    assert(ShouldFinishCampMove(12.0f, CAMP_ARRIVAL_RANGE_YD, 15000, CAMP_MOVE_TIMEOUT_MS));

    // Slope / ground height guard
    assert(IsCampTerrainLevel(80.0f, 81.5f));
    assert(IsCampTerrainLevel(80.0f, 83.0f));
    assert(!IsCampTerrainLevel(89.8f, 81.4f));
    assert(!IsCampTerrainLevel(80.0f, 83.1f));

    // Abandon
    assert(ShouldAbandonCamp(true, true, true, true, 0, 1000));
    assert(ShouldAbandonCamp(false, false, true, true, 0, 1000));
    assert(ShouldAbandonCamp(false, true, false, true, 0, 1000));
    assert(ShouldAbandonCamp(false, true, true, false, 0, 1000));
    assert(ShouldAbandonCamp(false, true, true, true, 1000, 1000));
    assert(!ShouldAbandonCamp(false, true, true, true, 999, 1000));
    assert(!ShouldAbandonCamp(false, true, true, true, 0, 0));

    return 0;
}
