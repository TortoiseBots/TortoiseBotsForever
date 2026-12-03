// Standalone test for runtime/GuildOrderSourcesPolicy.h: the pure guild-order
// source rules (level window, skinning skill, chance filter, zone scoring).
#include "../runtime/GuildOrderSourcesPolicy.h"

#include <algorithm>
#include <cstdio>
#include <vector>

using namespace TortoiseBots::GuildOrders;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main()
{
    CHECK(kSourceLevelMargin == 3);
    CHECK(kGatherTripMinLevel == 10);
    CHECK(kMinFarmDropChancePct == 1.0f);
    CHECK(kMinCreatureDropChancePct == 3.0f);
    CHECK(kDropLevelMargin == 2);

    // A creature drop has its own floor (a 1% trade good is not a farm plan)
    // and a kill gate two levels past the bot, not the gather window.
    CHECK(CreatureDropChanceFarmable(3.0f));
    CHECK(CreatureDropChanceFarmable(100.0f));
    CHECK(!CreatureDropChanceFarmable(2.9f));
    CHECK(!CreatureDropChanceFarmable(0.0f));
    CHECK(DropSourceLevelFits(12, 10));
    CHECK(!DropSourceLevelFits(13, 10));
    CHECK(!DropSourceLevelFits(0, 10));
    CHECK(DropSourceLevelFits(5, 10));

    CHECK(SourceLevelFits(27, 24));
    CHECK(SourceLevelFits(30, 30));
    CHECK(!SourceLevelFits(28, 24));
    CHECK(!SourceLevelFits(0, 24));
    // Faction relations (the planner refuses creatures the bot cannot
    // attack): hostile by mask pair either way, by either side's enemy
    // list, and not hostile when neither side's masks or lists say so
    // (neutral same-faction mobs like the Rebel Watchman). Masks mirror
    // the core FactionMasks (player 1, alliance 2, horde 4, monster 8).
    {
        FactionTemplateMasks ally = { 1, 3, 12, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        FactionTemplateMasks monster = { 14, 8, 3, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        FactionTemplateMasks sameSide = { 11, 3, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        CHECK(FactionTemplatesHostile(ally, monster));
        CHECK(FactionTemplatesHostile(monster, ally));
        CHECK(!FactionTemplatesHostile(ally, sameSide));
        FactionTemplateMasks listed = { 90, 8, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        FactionTemplateMasks hater = { 2, 5, 0, 0, { 90, 0, 0, 0 }, { 0, 0, 0, 0 } };
        CHECK(FactionTemplatesHostile(hater, listed));
        CHECK(FactionTemplatesHostile(listed, hater));
        CHECK(!FactionTemplatesHostile(ally, ally));

        // Order prey: a neutral beast (boar faction 189, no relation) is
        // attackable, a friendly creature is not, and neither is the same
        // faction template.
        FactionTemplateMasks boar = { 189, 0, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        CHECK(FactionTemplatesAttackable(ally, monster));
        CHECK(FactionTemplatesAttackable(ally, boar));
        CHECK(!FactionTemplatesFriendly(ally, boar));
        FactionTemplateMasks friendlyMask = { 55, 3, 0, 3, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        CHECK(FactionTemplatesFriendly(ally, friendlyMask));
        CHECK(!FactionTemplatesAttackable(ally, friendlyMask));
        FactionTemplateMasks friendlyList = { 55, 0, 0, 0, { 0, 0, 0, 0 }, { 1, 0, 0, 0 } };
        CHECK(FactionTemplatesFriendly(ally, friendlyList));
        CHECK(!FactionTemplatesAttackable(ally, friendlyList));
        CHECK(FactionTemplatesFriendly(ally, ally));
        CHECK(!FactionTemplatesAttackable(ally, ally));
    }

    CHECK(SkinningSkillForMobLevel(1) == 1);
    CHECK(SkinningSkillForMobLevel(9) == 1);
    CHECK(SkinningSkillForMobLevel(10) == 1);
    CHECK(SkinningSkillForMobLevel(15) == 50);
    CHECK(SkinningSkillForMobLevel(19) == 90);
    CHECK(SkinningSkillForMobLevel(20) == 100);
    CHECK(SkinningSkillForMobLevel(30) == 150);
    CHECK(SkinningSkillForMobLevel(60) == 300);

    CHECK(ZoneScore(10, 50.0f) == ZoneScore(25, 20.0f));
    CHECK(ZoneScore(10, 50.0f) > ZoneScore(10, 20.0f));
    CHECK(ZoneScore(0, 100.0f) == 0.0);

    CHECK(DropChanceFarmable(1.0f, false));
    CHECK(DropChanceFarmable(50.0f, false));
    CHECK(!DropChanceFarmable(0.9f, false));
    CHECK(!DropChanceFarmable(50.0f, true));
    CHECK(!DropChanceFarmable(0.0f, false));

    CHECK(EqualShareChance(0) == 0.0f);
    CHECK(EqualShareChance(4) == 25.0f);
    CHECK(MemberChance(30.0f, 25.0f) == 30.0f);
    CHECK(MemberChance(0.0f, 25.0f) == 25.0f);
    CHECK(ReferenceGate(50.0f, 25.0f) == 0.5f);
    CHECK(ReferenceGate(0.0f, 25.0f) == 0.25f);
    CHECK(ReferenceGate(100.0f, 25.0f) == 1.0f);
    CHECK(ReferenceGate(0.0f, 0.0f) == 0.0f);

    CHECK(OrderVerdict(false, 0, false, false) == OrderReason::NoSource);
    CHECK(OrderVerdict(false, 0, false, false, false, true) == OrderReason::Elite);
    CHECK(OrderVerdict(false, 0, true, true, false, true) == OrderReason::NoSource);
    CHECK(OrderVerdict(true, 2, false, true) == OrderReason::LowLevel);
    CHECK(OrderVerdict(false, 2, false, true) == OrderReason::NoSkill);
    CHECK(OrderVerdict(false, 1, false, true) == OrderReason::LowSkill);
    CHECK(OrderVerdict(false, 0, false, true) == OrderReason::NoRange);
    CHECK(OrderVerdict(false, 0, true, true) == OrderReason::NoSource);
    CHECK(OrderVerdict(false, 2, false, true, true) == OrderReason::NoRange);
    CHECK(OrderVerdict(false, 1, true, true, true) == OrderReason::LowSkill);
    CHECK(CraftRecipeVerdict(true) == OrderReason::None);
    CHECK(CraftRecipeVerdict(false) == OrderReason::NoRecipe);
    CHECK(OrderModeSkipsGates(true, true));
    CHECK(!OrderModeSkipsGates(true, false));
    CHECK(!OrderModeSkipsGates(false, true));
    CHECK(!OrderModeSkipsGates(false, false));

    CHECK(CreatureRankExcludedFromSoloFarm(1));
    CHECK(CreatureRankExcludedFromSoloFarm(2));
    CHECK(CreatureRankExcludedFromSoloFarm(3));
    CHECK(!CreatureRankExcludedFromSoloFarm(0));
    CHECK(!CreatureRankExcludedFromSoloFarm(4));

    CHECK(ExpectedKills(10, 40.0f) == 25.0);
    CHECK(ExpectedKills(20, 100.0f) == 20.0);
    CHECK(ExpectedKills(5, 0.22f) > 2000.0);
    CHECK(ExpectedKills(10, 0.0f) > 200.0);

    CHECK(EstimateDifficulty(20.0) == OrderDifficulty::Easy);
    CHECK(EstimateDifficulty(30.0) == OrderDifficulty::Easy);
    CHECK(EstimateDifficulty(31.0) == OrderDifficulty::Medium);
    CHECK(EstimateDifficulty(200.0) == OrderDifficulty::Medium);
    CHECK(EstimateDifficulty(201.0) == OrderDifficulty::Hard);
    CHECK(EstimateDifficulty(ExpectedKills(10, 40.0f)) == OrderDifficulty::Easy);
    CHECK(EstimateDifficulty(ExpectedKills(5, 0.22f)) == OrderDifficulty::Hard);
    CHECK(EstimateDifficulty(ExpectedKills(20, 100.0f)) == OrderDifficulty::Easy);
    CHECK(EstimateDifficulty(ExpectedKills(200, 100.0f)) == OrderDifficulty::Medium);

    CHECK(OutgrownFloorApplies(false));
    CHECK(!OutgrownFloorApplies(true));

    // Fallback tier: one level past the plan, still inside the grind cap.
    CHECK(kFallbackLevelMargin == 4);
    CHECK(FallbackSourceLevelFits(34, 30));
    CHECK(FallbackSourceLevelFits(27, 24));
    CHECK(!FallbackSourceLevelFits(35, 30));
    CHECK(!FallbackSourceLevelFits(0, 30));
    CHECK(!SourceLevelFits(34, 30) && FallbackSourceLevelFits(34, 30));
    // Solo farm legs never plan instance zones: the open-world continents
    // pass, dungeons/raids/BGs (Deadmines 36, Scarlet Monastery 43, the
    // custom 822 map) do not.
    CHECK(FarmZoneMapSoloWalkable(0));
    CHECK(FarmZoneMapSoloWalkable(1));
    CHECK(FarmZoneMapSoloWalkable(530));
    CHECK(FarmZoneMapSoloWalkable(571));
    CHECK(!FarmZoneMapSoloWalkable(36));
    CHECK(!FarmZoneMapSoloWalkable(43));
    CHECK(!FarmZoneMapSoloWalkable(822));

    CHECK(FarPartitionSkipApplies(false));
    CHECK(!FarPartitionSkipApplies(true));

    // The farm leg walks its own continent: a zone elsewhere is never
    // reachable, and a far zone is reachable only by a flight to a KNOWN
    // node that the taxi graph joins to the bot's master and that saves a
    // long walk.
    {
        CHECK(kFarmWalkReachYd == 1500.0f);
        CHECK(kFarmFlightSavedYd == 500.0f);

        FarmZoneTravelInputs sea;
        sea.onBotMap = false;
        sea.walkYd = 200.0f;
        CHECK(!FarmZoneTravelReachable(sea));

        FarmZoneTravelInputs near;
        near.onBotMap = true;
        near.walkYd = 1400.0f;
        CHECK(FarmZoneTravelReachable(near));

        FarmZoneTravelInputs farUnknown = near;
        farUnknown.walkYd = 4000.0f;
        CHECK(!FarmZoneTravelReachable(farUnknown));

        FarmZoneTravelInputs farKnown = farUnknown;
        farKnown.destinationKnown = true;
        farKnown.routeFound = true;
        farKnown.toMasterYd = 100.0f;
        farKnown.fromLandingYd = 400.0f;
        CHECK(FarmZoneTravelReachable(farKnown));

        // The flight has to save a long walk, not just exist.
        FarmZoneTravelInputs farShort = farKnown;
        farShort.walkYd = 1600.0f;
        farShort.toMasterYd = 1200.0f;
        farShort.fromLandingYd = 300.0f;
        CHECK(!FarmZoneTravelReachable(farShort));

        FarmZoneTravelInputs farNoRoute = farKnown;
        farNoRoute.routeFound = false;
        CHECK(!FarmZoneTravelReachable(farNoRoute));
    }

    // A failed farm target is remembered per point inside the window, never
    // forever; the stamp is uptime ms and may wrap.
    CHECK(!FarmZoneFailureFresh(0, 12345));
    CHECK(FarmZoneFailureFresh(1000, 1000 + kFarmZoneUnreachableMs - 1));
    CHECK(!FarmZoneFailureFresh(1000, 1000 + kFarmZoneUnreachableMs));
    CHECK(FarmZoneFailureFresh(0xFFFFFF00u, 0x00001000u));
    CHECK(TravelPathUnreachable("incomplete"));
    CHECK(TravelPathUnreachable("nopath"));
    CHECK(!TravelPathUnreachable("complete"));
    CHECK(!TravelPathUnreachable("not-using-path"));
    CHECK(!TravelPathUnreachable("crossmap"));

    // One failed target point never costs the zone: the leg tries the zone's
    // other farm spots first. Two different points inside the window do.
    {
        uint32_t const now = 100000;
        std::vector<FarmZoneTargetFailure> zoneFailures;
        CHECK(!FarmZoneSkipped(zoneFailures, now));

        FarmZoneTargetPoint const a = FarmZoneTargetPointAt(0, 100.0f, 200.0f, 30.0f);
        FarmZoneTargetPoint const b = FarmZoneTargetPointAt(0, 400.0f, 500.0f, 60.0f);
        // Same 10 yd cell, different rounding noise: still one target.
        FarmZoneTargetPoint const aAgain = FarmZoneTargetPointAt(0, 104.0f, 205.0f, 31.0f);
        // Same coordinates on another map is another target.
        FarmZoneTargetPoint const aOtherMap = FarmZoneTargetPointAt(1, 100.0f, 200.0f, 30.0f);
        CHECK(a == aAgain);
        CHECK(!(a == b));
        CHECK(!(a == aOtherMap));

        RecordFarmZoneTargetFailure(zoneFailures, a, now);
        CHECK(zoneFailures.size() == 1);
        CHECK(!FarmZoneSkipped(zoneFailures, now));
        CHECK(FarmZoneFailedTargets(zoneFailures, now) == 1);

        RecordFarmZoneTargetFailure(zoneFailures, aAgain, now + 1000);
        CHECK(zoneFailures.size() == 1); // repeat at the same spot refreshes, adds no target
        CHECK(!FarmZoneSkipped(zoneFailures, now + 1000));

        RecordFarmZoneTargetFailure(zoneFailures, b, now + 2000);
        CHECK(FarmZoneFailedTargets(zoneFailures, now + 2000) == 2);
        CHECK(FarmZoneSkipped(zoneFailures, now + 2000));

        // A third point on another map does not change the count.
        RecordFarmZoneTargetFailure(zoneFailures, aOtherMap, now + 3000);
        CHECK(FarmZoneFailedTargets(zoneFailures, now + 3000) == 3);

        // Only the two fresh points count: the first two age out, so the zone
        // stops being skipped once its zoneFailures leave the window.
        CHECK(FarmZoneFailedTargets(zoneFailures, now + kFarmZoneUnreachableMs + 2500) == 1);
        CHECK(!FarmZoneSkipped(zoneFailures, now + kFarmZoneUnreachableMs + 2500));
        CHECK(!FarmZoneSkipped(zoneFailures, now + kFarmZoneUnreachableMs + 3500));

        // Stale stamps drop when the next failure is recorded.
        RecordFarmZoneTargetFailure(zoneFailures, b, now + kFarmZoneUnreachableMs + 4000);
        CHECK(zoneFailures.size() == 1);
        CHECK(!FarmZoneSkipped(zoneFailures, now + kFarmZoneUnreachableMs + 4000));

        // A zero clock never records (0 is the "never failed" stamp).
        std::vector<FarmZoneTargetFailure> zeroClock;
        RecordFarmZoneTargetFailure(zeroClock, a, 0);
        CHECK(zeroClock.empty());
    }

    // The only zone-level skip is a dry one: two distinct target points that
    // the leg could not walk to inside the window. Travel time alone never
    // skips a zone, so the plan holds the ground it chose.
    {
        uint32_t const now = 500000;
        std::vector<FarmZoneTargetFailure> dry;
        CHECK(!FarmZoneSkipped(dry, now));
        RecordFarmZoneTargetFailure(dry, FarmZoneTargetPointAt(1, 10.0f, 20.0f, 30.0f), now);
        CHECK(FarmZoneFailedTargets(dry, now) == 1);
        CHECK(!FarmZoneSkipped(dry, now));
        RecordFarmZoneTargetFailure(dry, FarmZoneTargetPointAt(1, 400.0f, 20.0f, 30.0f), now + 1000);
        CHECK(FarmZoneSkipped(dry, now + 1000));
        // Both age out and the zone is workable again.
        CHECK(!FarmZoneSkipped(dry, now + kFarmZoneUnreachableMs + 1000));
    }

    // Nearest first, but a zone the travel layer's route gate rejects ranks
    // after the nearer-or-farther zones it accepts.
    {
        FarmZone rejected;
        rejected.zoneId = 1;
        rejected.onBotMap = true;
        rejected.distanceSq = 25.0f;
        rejected.score = 900.0;
        rejected.reachable = false;
        FarmZone accepted = rejected;
        accepted.zoneId = 2;
        accepted.distanceSq = 2500.0f;
        accepted.score = 5.0;
        accepted.reachable = true;

        std::vector<FarmZone> order { rejected, accepted };
        std::sort(order.begin(), order.end(), FarmZoneBefore);
        CHECK(order[0].zoneId == 2);
        CHECK(FarmZoneBefore(accepted, rejected));
        CHECK(!FarmZoneBefore(rejected, accepted));

        // A reachable cross-map zone still ranks after every same-map zone.
        FarmZone seaAccepted = accepted;
        seaAccepted.zoneId = 3;
        seaAccepted.onBotMap = false;
        CHECK(FarmZoneBefore(rejected, seaAccepted));
    }

    // A lower zone is safer ground for the same item, so it ranks before a
    // fitting zone higher up even when that one is nearer; an unknown level
    // never wins the key.
    {
        FarmZone lowSafe;
        lowSafe.zoneId = 60;
        lowSafe.onBotMap = true;
        lowSafe.distanceSq = 1000000.0f;
        lowSafe.zoneLevel = 10;
        lowSafe.safe = true;
        FarmZone highSafe = lowSafe;
        highSafe.zoneId = 61;
        highSafe.distanceSq = 25.0f;
        highSafe.zoneLevel = 25;
        highSafe.safe = true;

        std::vector<FarmZone> order { highSafe, lowSafe };
        std::sort(order.begin(), order.end(), FarmZoneBefore);
        CHECK(order[0].zoneId == 60);
        CHECK(FarmZoneBefore(lowSafe, highSafe));
        CHECK(!FarmZoneBefore(highSafe, lowSafe));

        FarmZone unknown = lowSafe;
        unknown.zoneId = 62;
        unknown.zoneLevel = 0;
        CHECK(FarmZoneBefore(lowSafe, unknown));
        CHECK(!FarmZoneBefore(unknown, lowSafe));
    }

    // Two servable zones: the near one is picked even though the far one is
    // richer; a zone on another continent ranks after both. Then the near
    // zone is dropped and the pick moves on.
    {
        FarmZone near;
        near.zoneId = 10;
        near.onBotMap = true;
        near.distanceSq = 25.0f;
        near.score = 10.0;
        FarmZone far;
        far.zoneId = 20;
        far.onBotMap = true;
        far.distanceSq = 900.0f;
        far.score = 500.0;
        FarmZone sea;
        sea.zoneId = 30;
        sea.onBotMap = false;
        sea.score = 9000.0;

        std::vector<FarmZone> zones { far, sea, near };
        std::sort(zones.begin(), zones.end(), FarmZoneBefore);
        CHECK(zones.size() == 3);
        CHECK(zones[0].zoneId == 10);
        CHECK(zones[1].zoneId == 20);
        CHECK(zones[2].zoneId == 30);
        CHECK(FarmZoneBefore(near, sea));
        CHECK(!FarmZoneBefore(sea, near));

        std::vector<uint8_t> nearFailed { 1, 0, 0 };
        DropUnreachableFarmZones(zones, nearFailed);
        CHECK(zones.size() == 2);
        CHECK(zones[0].zoneId == 20);
        CHECK(zones[1].zoneId == 30);

        std::vector<FarmZone> allFlagged { near, far };
        std::vector<uint8_t> all { 1, 1 };
        DropUnreachableFarmZones(allFlagged, all);
        CHECK(allFlagged.size() == 2); // no reachable zone: keep the plan, the order must not read nosource
    }

    // Fishing zones carry their FISH_LOCATION spot as the farm point. Two
    // zones with spots on the bot's map: the nearer spot wins though the far
    // zone is richer. Without a spot on the bot's map a zone has no distance
    // and ranks after every zone that has one, by score then zone id (the old
    // order among those). No zone is ranked at the origin.
    {
        FarmZone nearFish;
        nearFish.zoneId = 40;
        nearFish.onBotMap = true;
        nearFish.distanceSq = 25.0f;
        nearFish.score = 100.0;
        FarmZone farFish;
        farFish.zoneId = 41;
        farFish.onBotMap = true;
        farFish.distanceSq = 900.0f;
        farFish.score = 5000.0;

        std::vector<FarmZone> withSpots { farFish, nearFish };
        std::sort(withSpots.begin(), withSpots.end(), FarmZoneBefore);
        CHECK(withSpots[0].zoneId == 40);
        CHECK(withSpots[1].zoneId == 41);

        FarmZone richNoSpot;
        richNoSpot.zoneId = 50;
        richNoSpot.onBotMap = false;
        richNoSpot.score = 9000.0;
        FarmZone leanTieHigh;
        leanTieHigh.zoneId = 52;
        leanTieHigh.onBotMap = false;
        leanTieHigh.score = 10.0;
        FarmZone leanTieLow;
        leanTieLow.zoneId = 51;
        leanTieLow.onBotMap = false;
        leanTieLow.score = 10.0;

        std::vector<FarmZone> mixed { leanTieHigh, richNoSpot, nearFish, leanTieLow };
        std::sort(mixed.begin(), mixed.end(), FarmZoneBefore);
        CHECK(mixed.size() == 4);
        CHECK(mixed[0].zoneId == 40);
        CHECK(mixed[1].zoneId == 50);
        CHECK(mixed[2].zoneId == 51);
        CHECK(mixed[3].zoneId == 52);
    }

    // A solo order bot: a zone above its level is not safe, and a safe zone
    // ranks before a nearer unsafe one on the same map.
    {
        CHECK(FarmZoneSafe(22, 22));
        CHECK(!FarmZoneSafe(25, 22));
        CHECK(!FarmZoneSafe(0, 22));
        FarmZone nearUnsafe;
        nearUnsafe.zoneId = 11; nearUnsafe.onBotMap = true; nearUnsafe.reachable = true;
        nearUnsafe.distanceSq = 100.0f; nearUnsafe.safe = false;
        FarmZone farSafe = nearUnsafe;
        farSafe.zoneId = 38; farSafe.distanceSq = 9000.0f; farSafe.safe = true;
        CHECK(FarmZoneBefore(farSafe, nearUnsafe));
        CHECK(!FarmZoneBefore(nearUnsafe, farSafe));
    }

    // Node guards: lone lower mobs are fine; a pack, an elite or a mob above
    // the bot's level makes the node one to skip.
    {
        std::vector<NodeGuard> none;
        CHECK(!NodeGuarded(none, 30));
        CHECK(!NodeGuarded(std::vector<NodeGuard>{ { 28, false } }, 30));
        CHECK(!NodeGuarded(std::vector<NodeGuard>{ { 24, false }, { 25, false } }, 30));
        CHECK(NodeGuarded(std::vector<NodeGuard>{ { 28, false }, { 27, false } }, 30));
        CHECK(NodeGuarded(std::vector<NodeGuard>{ { 31, false } }, 30));
        CHECK(NodeGuarded(std::vector<NodeGuard>{ { 20, true } }, 30));
    }

    // Farm spots: a rich spot a bit further beats a lone node next door, a
    // spot across the continent does not beat a decent one nearby.
    {
        CHECK(FarmSpotScore(0.0f, 10.0f) == 0.0f);
        CHECK(FarmSpotScore(3.0f, 300.0f) > FarmSpotScore(0.5f, 20.0f));
        CHECK(FarmSpotScore(2.0f, 200.0f) > FarmSpotScore(3.0f, 6000.0f));
        std::vector<SpotGuard> calm{ { 18, false }, { 19, false }, { 20, false } };
        CHECK(!FarmSpotDangerous(calm, 22));
        CHECK(FarmSpotDangerous(std::vector<SpotGuard>{ { 18, true } }, 22));
        CHECK(FarmSpotDangerous(std::vector<SpotGuard>{ { 25, false }, { 26, false } }, 22));
        // Two at or above the bot's level are a pack it cannot outmatch; one
        // at its level between lower mobs is the normal cost of a spot.
        CHECK(FarmSpotDangerous(std::vector<SpotGuard>{ { 23, false }, { 24, false }, { 20, false } }, 22));
        CHECK(FarmSpotDangerous(std::vector<SpotGuard>{ { 22, false }, { 22, false } }, 22));
        CHECK(!FarmSpotDangerous(std::vector<SpotGuard>{ { 23, false }, { 18, false }, { 19, false } }, 22));
        CHECK(FarmSpotDangerous(std::vector<SpotGuard>{ { 30, false }, { 32, false }, { 20, false } }, 22));
        CHECK(!FarmSpotDangerous(std::vector<SpotGuard>{}, 22));
        // The best spot score ranks two usable zones before the distance does.
        FarmZone nearPoor;
        nearPoor.zoneId = 1; nearPoor.onBotMap = true; nearPoor.reachable = true; nearPoor.safe = true;
        nearPoor.distanceSq = 100.0f; nearPoor.spotScore = 0.3f;
        FarmZone farRich = nearPoor;
        farRich.zoneId = 2; farRich.distanceSq = 400000.0f; farRich.spotScore = 1.1f;
        CHECK(FarmZoneBefore(farRich, nearPoor));
    }

    if (failures == 0)
        std::printf("test_guild_order_sources_policy ok\n");
    return failures ? 1 : 0;
}
