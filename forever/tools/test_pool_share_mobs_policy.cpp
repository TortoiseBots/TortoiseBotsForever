// Standalone test of #24's pool-share rule (ai/playerbot/policy/world/PoolShareMobsPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_pool_share_mobs_policy.cpp -o /tmp/test_pool_share_mobs_policy && /tmp/test_pool_share_mobs_policy
//
// The scene is an Elwynn camp: one real player working Kobold Camp Cleanup (entry 6 is its MONSTER objective), one quest item
// dropper, forward and side spots, and the bots' own quest site. The rule only ever answers "may this pool bot start this fight"
// and "who is ahead of me at this quest spot"; self-defence is the attackers loop of FindTargetForGrinding and is not
// represented here.
#include "ai/playerbot/policy/world/PoolShareMobsPolicy.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace w = TortoiseBots::world;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
w::ShareMobsConfig Defaults()
{
    w::ShareMobsConfig config;
    config.enabled = true;
    return config;
}

w::PlayerRow Player(std::uint64_t guid, float x, float y)
{
    w::PlayerRow row;
    row.guid = guid;
    row.mapId = 0;
    row.instanceId = 0;
    row.x = x;
    row.y = y;
    row.z = 0.0f;
    return row;
}

w::MobPoint Mob(float x, float y, std::uint32_t entry = 299)
{
    w::MobPoint mob;
    mob.mapId = 0;
    mob.instanceId = 0;
    mob.x = x;
    mob.y = y;
    mob.z = 0.0f;
    mob.entry = entry;
    return mob;
}

w::BotFacts PoolBot(w::ShareMobsConfig const& config)
{
    w::BotFacts facts;
    facts.switchOn = config.enabled;
    facts.poolBot = true;
    facts.freeBot = true;
    return facts;
}

bool Holds(std::vector<std::uint32_t> const& ids, std::uint32_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
}

int main()
{
    // ---- the config and the gate ---------------------------------------------------------------------------------------
    w::ShareMobsConfig const config = Defaults();
    CHECK(!w::ShareMobsConfig{}.enabled);                      // the switch is OFF until the live rows prove it
    CHECK(w::ShareMobsConfig{}.nearYd == 30.0f);
    CHECK(w::ShareMobsConfig{}.farYd == 60.0f);
    CHECK(w::ShareMobsConfig{}.questSpotCap == 3);
    CHECK(w::ShareMobsConfig{}.giveUpSeconds == 600);

    // DisabledNeverApplies: the switch alone turns every decision off.
    {
        w::ShareMobsConfig off = config;
        off.enabled = false;
        w::BotFacts facts = PoolBot(off);
        CHECK(!w::ShareMobsApplies(facts));
        CHECK(w::JudgeMob(off, Player(1, 0.0f, 0.0f), 0, Mob(5.0f, 0.0f), false) == w::MobVerdict::None);
        std::vector<w::PlayerRow> rows{ Player(1, 0.0f, 0.0f) };
        CHECK(!w::SpotWorkedByPlayer(off, rows, 0, 0, 0.0f, 0.0f, 0.0f, off.farYd));
    }

    CHECK(w::ShareMobsApplies(PoolBot(config)));

    // OwnedHiredGuildGroupedNeverApply: each of the four kinds of bot the rule never touches, one at a time.
    {
        w::BotFacts hired = PoolBot(config);
        hired.hasRealPlayerMaster = true;
        CHECK(!w::ShareMobsApplies(hired));
        w::BotFacts owned = PoolBot(config);
        owned.owned = true;
        CHECK(!w::ShareMobsApplies(owned));
        w::BotFacts guildOrder = PoolBot(config);
        guildOrder.openGuildOrder = true;
        CHECK(!w::ShareMobsApplies(guildOrder));
        w::BotFacts grouped = PoolBot(config);
        grouped.groupHasRealPlayer = true;
        CHECK(!w::ShareMobsApplies(grouped));
        w::BotFacts notPool = PoolBot(config);
        notPool.poolBot = false;
        CHECK(!w::ShareMobsApplies(notPool));
        w::BotFacts notFree = PoolBot(config);
        notFree.freeBot = false;
        CHECK(!w::ShareMobsApplies(notFree));
    }

    // InstanceNeverApplies: dungeons, raids, battlegrounds and arenas.
    {
        w::BotFacts instance = PoolBot(config);
        instance.mapInstanceable = true;
        CHECK(!w::ShareMobsApplies(instance));
    }

    // ---- the row's quest needs ------------------------------------------------------------------------------------------
    // Only an objective a kill or a drop can serve, and only while it is still open, enters the lists.
    {
        w::PlayerRow row;
        w::AddQuestObjective(row, w::QuestNeedKind::Monster, 6, 10, false);
        w::AddQuestObjective(row, w::QuestNeedKind::Item, 12345, 4, false);
        CHECK(Holds(row.monsterEntries, 6));
        CHECK(Holds(row.itemIds, 12345));

        // CompleteObjectiveNotKept: an objective the player has already finished never keeps a bot away from the mob.
        w::AddQuestObjective(row, w::QuestNeedKind::Monster, 400, 10, true);
        w::AddQuestObjective(row, w::QuestNeedKind::Item, 777, 1, true);
        CHECK(!Holds(row.monsterEntries, 400));
        CHECK(!Holds(row.itemIds, 777));

        // OtherObjectivesNotKept: talk-to, gameobject and currency objectives, a zero count and an empty object id add
        // nothing either.
        w::AddQuestObjective(row, w::QuestNeedKind::None, 6, 10, false);
        w::AddQuestObjective(row, w::QuestNeedKind::Monster, 6, 0, false);
        w::AddQuestObjective(row, w::QuestNeedKind::Item, 0, 3, false);
        CHECK(row.monsterEntries.size() == 1);
        CHECK(row.itemIds.size() == 1);
    }

    // ---- the mob rule ---------------------------------------------------------------------------------------------------
    // A quest player at the camp corner: entry 6 is a kobold, item 12345 is the candle.
    w::PlayerRow questPlayer = Player(1000, 100.0f, 100.0f);
    // He is fighting at the camp and has been for the minimum time: the near ring answers NearPlayer for any mob.
    questPlayer.inCombat = true;
    questPlayer.workMs = w::ShareMobsWorkMinMs;
    questPlayer.monsterEntries = { 6, 299, 400 };
    questPlayer.itemIds = { 12345 };
    CHECK(questPlayer.needsMonster(6));
    CHECK(questPlayer.needsMonster(400));
    CHECK(!questPlayer.needsMonster(7));
    CHECK(questPlayer.needsItem(12345));
    CHECK(!questPlayer.needsItem(12346));
    std::uint64_t const otherGroup = 0x777;

    // UntappedMobNextToPlayerIsSkipped: any mob, any faction, 10 yd away and no quest need at all.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(110.0f, 100.0f, 1), false) == w::MobVerdict::NearPlayer);
    // The near ring includes its own edge.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(130.0f, 100.0f, 1), false) == w::MobVerdict::NearPlayer);

    // MobBeyondNearRadiusIsPicked: a plain mob in the ring between the radii.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(145.0f, 100.0f, 1), false) == w::MobVerdict::None);

    // QuestMobWithinFarRadiusIsSkipped: the entry the player's open quest names, between the radii.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(150.0f, 100.0f, 299), false) == w::MobVerdict::QuestNearPlayer);
    // ... and at the far edge exactly.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(160.0f, 100.0f, 299), false) == w::MobVerdict::QuestNearPlayer);

    // QuestItemDropperWithinFarRadiusIsSkipped: the entry is unknown to the list, its loot is not.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(140.0f, 100.0f, 77), true) == w::MobVerdict::QuestNearPlayer);

    // QuestMobBeyondFarRadiusIsPicked: one yard past the far ring is another fight.
    CHECK(w::JudgeMob(config, questPlayer, 0, Mob(160.5f, 100.0f, 299), true) == w::MobVerdict::None);

    // GroupmatePlayerIgnored: a real player of the bot's own party never makes it step aside, not even at 5 yd.
    w::PlayerRow mate = questPlayer;
    mate.groupGuid = otherGroup;
    CHECK(w::JudgeMob(config, mate, otherGroup, Mob(105.0f, 100.0f, 1), true) == w::MobVerdict::None);
    CHECK(w::JudgeMob(config, mate, 0, Mob(105.0f, 100.0f, 1), true) == w::MobVerdict::NearPlayer);

    // OtherMapIgnored: the same camp, another continent (and another instance of the same map).
    {
        w::MobPoint elsewhere = Mob(110.0f, 100.0f, 1);
        elsewhere.mapId = 1;
        CHECK(w::JudgeMob(config, questPlayer, 0, elsewhere, true) == w::MobVerdict::None);
        w::PlayerRow otherInstance = questPlayer;
        otherInstance.instanceId = 5;
        CHECK(w::JudgeMob(config, otherInstance, 0, Mob(110.0f, 100.0f, 1), true) == w::MobVerdict::None);
    }

    // Height counts as distance: a mob 50 yd straight down is not next to a player at ground level in the far ring sense.
    {
        w::MobPoint below = Mob(100.0f, 100.0f, 1);
        below.z = -50.0f;
        CHECK(w::JudgeMob(config, questPlayer, 0, below, false) == w::MobVerdict::None);
        below.z = -10.0f;
        CHECK(w::JudgeMob(config, questPlayer, 0, below, false) == w::MobVerdict::NearPlayer);
    }

    // ---- the grind spot -------------------------------------------------------------------------------------------------
    // SpotNearPlayerDropped: the camp the player works, and nothing else. A fresh Grind pick asks with the far ring.
    {
        std::vector<w::PlayerRow> rows{ questPlayer };
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 120.0f, 100.0f, 0.0f, config.farYd));
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 140.0f, 100.0f, 0.0f, config.farYd));   // between the rings
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 160.0f, 100.0f, 0.0f, config.farYd));   // the far edge
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 160.5f, 100.0f, 0.0f, config.farYd));  // one yard past it
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 200.0f, 100.0f, 0.0f, config.farYd));
        CHECK(!w::SpotWorkedByPlayer(config, rows, 1, 0, 120.0f, 100.0f, 0.0f, config.farYd));  // another map
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 3, 120.0f, 100.0f, 0.0f, config.farYd));  // another instance
        std::vector<w::PlayerRow> none;
        CHECK(!w::SpotWorkedByPlayer(config, none, 0, 0, 120.0f, 100.0f, 0.0f, config.farYd));
    }

    // HeldSpotNearPlayerExpires: a Grind target the bot already holds is left only when the player is in the near ring.
    {
        std::vector<w::PlayerRow> rows{ questPlayer };
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 110.0f, 100.0f, 0.0f, config.nearYd));
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 130.0f, 100.0f, 0.0f, config.nearYd));   // the near edge
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 140.0f, 100.0f, 0.0f, config.nearYd));  // dropped only, never expired
        CHECK(!w::SpotWorkedByPlayer(config, rows, 1, 0, 110.0f, 100.0f, 0.0f, config.nearYd));  // another map
    }

    // ---- the quest spot cap ---------------------------------------------------------------------------------------------
    // CapOrdersRealCompanionPoolById: a real player, then companions, then pool bots, each by guid.
    {
        std::vector<w::Worker> workers{
            { w::WorkerRank::PoolBot, 9 },
            { w::WorkerRank::PoolBot, 5 },
            { w::WorkerRank::Companion, 3 },
            { w::WorkerRank::RealPlayer, 100 },
        };
        w::SortWorkers(workers);
        CHECK(workers[0].rank == w::WorkerRank::RealPlayer && workers[0].guid == 100);
        CHECK(workers[1].rank == w::WorkerRank::Companion && workers[1].guid == 3);
        CHECK(workers[2].rank == w::WorkerRank::PoolBot && workers[2].guid == 5);
        CHECK(workers[3].rank == w::WorkerRank::PoolBot && workers[3].guid == 9);

        // Room for three: the second pool bot (guid 9) is the one past the cap and gives the objective up.
        CHECK(!w::PastQuestSpotCap(workers, 3, 100));
        CHECK(!w::PastQuestSpotCap(workers, 3, 3));
        CHECK(!w::PastQuestSpotCap(workers, 3, 5));
        CHECK(w::PastQuestSpotCap(workers, 3, 9));
        // A cap of one at a site nothing else works: the pool bot still works it.
        std::vector<w::Worker> alone{ { w::WorkerRank::PoolBot, 9 } };
        CHECK(!w::PastQuestSpotCap(alone, 1, 9));
        CHECK(!w::PastQuestSpotCap(alone, 1, 10));       // not at the site at all: never past the cap
    }

    // CapOrderIgnoresInputOrder: the same people in any order answer the same.
    {
        std::vector<w::Worker> ordered{
            { w::WorkerRank::RealPlayer, 100 }, { w::WorkerRank::Companion, 3 },
            { w::WorkerRank::PoolBot, 5 }, { w::WorkerRank::PoolBot, 9 },
        };
        std::vector<w::Worker> shuffled{
            { w::WorkerRank::PoolBot, 9 }, { w::WorkerRank::PoolBot, 5 },
            { w::WorkerRank::RealPlayer, 100 }, { w::WorkerRank::Companion, 3 },
        };
        std::vector<w::Worker> reversed(ordered.rbegin(), ordered.rend());
        for (std::uint64_t self : { std::uint64_t(100), std::uint64_t(3), std::uint64_t(5), std::uint64_t(9) })
        {
            bool const a = w::PastQuestSpotCap(ordered, 3, self);
            CHECK(a == w::PastQuestSpotCap(shuffled, 3, self));
            CHECK(a == w::PastQuestSpotCap(reversed, 3, self));
        }
        // Two pool bots and a companion, cap 2: the pool bot with the higher guid loses, whichever way the list came in.
        std::vector<w::Worker> pairA{ { w::WorkerRank::Companion, 1 }, { w::WorkerRank::PoolBot, 2 }, { w::WorkerRank::PoolBot, 3 } };
        std::vector<w::Worker> pairB{ { w::WorkerRank::PoolBot, 3 }, { w::WorkerRank::PoolBot, 2 }, { w::WorkerRank::Companion, 1 } };
        CHECK(!w::PastQuestSpotCap(pairA, 2, 2));
        CHECK(!w::PastQuestSpotCap(pairB, 2, 2));
        CHECK(w::PastQuestSpotCap(pairA, 2, 3));
        CHECK(w::PastQuestSpotCap(pairB, 2, 3));
    }

    // ---- the give-up book -----------------------------------------------------------------------------------------------
    // GiveUpExpiresAfterTenMinutes: the objective is off for ten minutes, then it may be picked again.
    {
        std::uint64_t const t0 = 1'000'000;
        w::GiveUpBook book;
        CHECK(!book.IsGivenUp(7, 55, t0));
        book.GiveUp(7, 55, t0, 600);
        CHECK(book.Size() == 1);
        CHECK(book.IsGivenUp(7, 55, t0));
        CHECK(book.IsGivenUp(7, 55, t0 + 599'000));
        CHECK(!book.IsGivenUp(7, 55, t0 + 600'000));      // ten minutes later exactly: expired
        CHECK(!book.IsGivenUp(7, 56, t0 + 1000));         // another objective of the same quest is untouched
        CHECK(!book.IsGivenUp(8, 55, t0 + 1000));         // another quest's same-numbered objective too
        // Booked again: the time restarts, one entry only.
        book.GiveUp(7, 55, t0 + 590'000, 600);
        CHECK(book.Size() == 1);
        CHECK(book.IsGivenUp(7, 55, t0 + 1'150'000));
        CHECK(!book.IsGivenUp(7, 55, t0 + 1'190'000 + 1000));
        // Two objectives of one quest, then the logout drops the whole book.
        book.GiveUp(7, 56, t0, 60);
        CHECK(book.Size() == 2);
        CHECK(book.IsGivenUp(7, 56, t0 + 59'000));
        CHECK(!book.IsGivenUp(7, 56, t0 + 60'000));
        book.Clear();
        CHECK(book.Size() == 0);
        CHECK(!book.IsGivenUp(7, 55, t0));
    }

    // ---- the clamps -----------------------------------------------------------------------------------------------------
    // ConfigClamps: every key pinned to its range, the far ring never tighter than the near one.
    {
        w::ShareMobsConfig low;
        low.enabled = true;
        low.nearYd = 1.0f;          // 5-100
        low.farYd = 10.0f;          // 5-150: in range above the clamped near radius
        low.questSpotCap = 0;       // 1-10
        low.giveUpSeconds = 1;      // 60-3600
        w::ShareMobsConfig const clampedLow = w::ClampShareMobsConfig(low);
        CHECK(clampedLow.enabled);
        CHECK(clampedLow.nearYd == 5.0f);
        CHECK(clampedLow.farYd == 10.0f);
        CHECK(clampedLow.questSpotCap == 1);
        CHECK(clampedLow.giveUpSeconds == 60);

        w::ShareMobsConfig high;
        high.enabled = true;
        high.nearYd = 9999.0f;      // 100
        high.farYd = 9999.0f;       // 150
        high.questSpotCap = 99;     // 10
        high.giveUpSeconds = 99'999; // 3600
        w::ShareMobsConfig const clampedHigh = w::ClampShareMobsConfig(high);
        CHECK(clampedHigh.nearYd == 100.0f);
        CHECK(clampedHigh.farYd == 150.0f);
        CHECK(clampedHigh.questSpotCap == 10);
        CHECK(clampedHigh.giveUpSeconds == 3600);

        // A far ring tighter than the near one reads as the near one; in range values are left alone.
        w::ShareMobsConfig crossed;
        crossed.enabled = true;
        crossed.nearYd = 40.0f;
        crossed.farYd = 35.0f;
        w::ShareMobsConfig const clampedCrossed = w::ClampShareMobsConfig(crossed);
        CHECK(clampedCrossed.nearYd == 40.0f);
        CHECK(clampedCrossed.farYd == 40.0f);
        w::ShareMobsConfig const inRange = w::ClampShareMobsConfig(config);
        CHECK(inRange.nearYd == 30.0f && inRange.farYd == 60.0f && inRange.questSpotCap == 3 && inRange.giveUpSeconds == 600);
    }

    // ---- working evidence: standing near is not working ----------------------------------------------------------------
    // Idle player next to the mob, no fight, no quest: the bot may start the fight and pick the spot.
    {
        w::PlayerRow idler = Player(2000, 100.0f, 100.0f);
        CHECK(!idler.workingCamp());
        CHECK(w::JudgeMob(config, idler, 0, Mob(105.0f, 100.0f, 1), false) == w::MobVerdict::None);
        std::vector<w::PlayerRow> rows{ idler };
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 105.0f, 100.0f, 0.0f, config.nearYd));
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 105.0f, 100.0f, 0.0f, config.farYd));
    }
    // A player running through the camp is in a fight for a moment: shorter than the minimum is not work.
    {
        w::PlayerRow passing = Player(2001, 100.0f, 100.0f);
        passing.inCombat = true;
        passing.workMs = w::ShareMobsWorkMinMs - 1;
        CHECK(!passing.workingCamp());
        CHECK(w::JudgeMob(config, passing, 0, Mob(105.0f, 100.0f, 1), false) == w::MobVerdict::None);
        std::vector<w::PlayerRow> rows{ passing };
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 105.0f, 100.0f, 0.0f, config.nearYd));
        CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, 105.0f, 100.0f, 0.0f, config.farYd));
    }
    // A player who has been grinding the camp for the minimum time: the bot steps aside from the mob and leaves the spot.
    {
        w::PlayerRow grinder = Player(2002, 100.0f, 100.0f);
        grinder.inCombat = true;
        grinder.workMs = w::ShareMobsWorkMinMs;
        CHECK(grinder.workingCamp());
        CHECK(w::JudgeMob(config, grinder, 0, Mob(105.0f, 100.0f, 1), false) == w::MobVerdict::NearPlayer);
        std::vector<w::PlayerRow> rows{ grinder };
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 105.0f, 100.0f, 0.0f, config.nearYd));
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 150.0f, 100.0f, 0.0f, config.farYd));
    }
    // A tagged mob is that player's work before the minimum time has passed; it is nobody else's.
    {
        w::MobPoint tagged = Mob(105.0f, 100.0f, 1);
        tagged.taggedBy = 2003;
        w::PlayerRow tagger = Player(2003, 100.0f, 100.0f);
        CHECK(w::JudgeMob(config, tagger, 0, tagged, false) == w::MobVerdict::NearPlayer);
        w::PlayerRow stranger = Player(2004, 100.0f, 100.0f);
        CHECK(w::JudgeMob(config, stranger, 0, tagged, false) == w::MobVerdict::None);
    }
    // Holding the quest still protects its mob between the rings, even while the player is not fighting.
    {
        w::PlayerRow idleHolder = Player(2005, 100.0f, 100.0f);
        idleHolder.monsterEntries = { 299 };
        CHECK(w::JudgeMob(config, idleHolder, 0, Mob(150.0f, 100.0f, 299), false) == w::MobVerdict::QuestNearPlayer);
        CHECK(w::JudgeMob(config, idleHolder, 0, Mob(105.0f, 100.0f, 299), false) == w::MobVerdict::NearPlayer);
    }

    // ---- M1: a drink between pulls is still work -----------------------------------------------------------------------
    // The clock is sampled once a second, as the host does: five seconds of pulling, a ten second drink, then pulling again.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        std::uint32_t work = 0;
        for (int second = 0; second < 6; ++second, now += 1000)
            work = clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= w::ShareMobsWorkMinMs);

        // Every sample of the drink: not in combat, and the camp is still his. Judge, the spot drop and the held-spot ring all
        // see a working player, so no fresh pick chooses the camp while he drinks.
        for (int second = 0; second < 9; ++second, now += 1000)
        {
            work = clock.Sample(now, false, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
            w::PlayerRow drinker = Player(3000, 100.0f, 100.0f);
            drinker.inCombat = false;
            drinker.workMs = work;
            CHECK(drinker.workingCamp());
            CHECK(w::JudgeMob(config, drinker, 0, Mob(105.0f, 100.0f, 1), false) == w::MobVerdict::NearPlayer);
            std::vector<w::PlayerRow> rows{ drinker };
            CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 140.0f, 100.0f, 0.0f, config.farYd));
        }
        // He pulls again ten seconds after the last blow (the grace is ten): the same clock goes on, it did not restart.
        work = clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= 15000);
    }
    // A drink longer than the grace ends the work; the camp is free again.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        std::uint32_t work = 0;
        for (int second = 0; second < 6; ++second, now += 1000)
            work = clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= w::ShareMobsWorkMinMs);
        now += w::ShareMobsWorkGraceMs + 1000;
        work = clock.Sample(now, false, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work == 0);
        w::PlayerRow gone = Player(3001, 100.0f, 100.0f);
        gone.workMs = work;
        CHECK(!gone.workingCamp());
        CHECK(w::JudgeMob(config, gone, 0, Mob(105.0f, 100.0f, 1), false) == w::MobVerdict::None);
        // Fighting again starts a fresh clock: three seconds of it are needed before the camp is his again.
        work = clock.Sample(now + 1000, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work < w::ShareMobsWorkMinMs);
    }
    // A scuffle of one second followed by standing around is not work: the grace keeps real work, it does not make work.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        now += 1000;
        clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        std::uint32_t work = 0;
        for (int second = 0; second < 8; ++second)
        {
            now += 1000;
            work = clock.Sample(now, false, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
            CHECK(work < w::ShareMobsWorkMinMs);
        }
    }

    // ---- M2: a fight that moves is not work on any camp ---------------------------------------------------------------
    // Three camps 100 yd apart along a road; the player drags a mob past them at 8 yd/s, fighting the whole way.
    {
        float const camps[3] = { 200.0f, 300.0f, 400.0f };
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        float x = 150.0f;
        bool anyWorking = false;
        for (int second = 0; second < 40; ++second, now += 1000, x += 8.0f)
        {
            std::uint32_t const work = clock.Sample(now, true, 0, 0, x, 100.0f, 0.0f, config.nearYd);
            w::PlayerRow runner = Player(3100, x, 100.0f);
            runner.inCombat = true;
            runner.workMs = work;
            for (float camp : camps)
            {
                if (runner.workingCamp())
                    anyWorking = true;
                CHECK(w::JudgeMob(config, runner, 0, Mob(camp, 100.0f, 1), false) == w::MobVerdict::None);
                std::vector<w::PlayerRow> rows{ runner };
                CHECK(!w::SpotWorkedByPlayer(config, rows, 0, 0, camp, 100.0f, 0.0f, config.nearYd));
                w::SpotYieldFacts facts;
                facts.worked = w::SpotWorkedByPlayer(config, rows, 0, 0, camp, 100.0f, 0.0f, config.nearYd);
                facts.alternative = true;
                CHECK(!w::ShouldLeaveGrindSpot(config, facts, now));
            }
        }
        CHECK(!anyWorking);
        // A mounted player at 14 yd/s: the same.
        w::WorkClock fast;
        float fx = 0.0f;
        std::uint64_t fastNow = 100'000;
        for (int second = 0; second < 30; ++second, fastNow += 1000, fx += 14.0f)
            CHECK(fast.Sample(fastNow, true, 0, 0, fx, 0.0f, 0.0f, config.nearYd) < w::ShareMobsWorkMinMs);
    }
    // The same player standing and fighting AT a camp for the minimum time does move its bots.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        std::uint32_t work = 0;
        float x = 300.0f;
        for (int second = 0; second < 4; ++second, now += 1000, x += 2.0f)   // a few yards of sidestepping: still the camp
            work = clock.Sample(now, true, 0, 0, x, 100.0f, 0.0f, config.nearYd);
        w::PlayerRow grinder = Player(3101, x, 100.0f);
        grinder.inCombat = true;
        grinder.workMs = work;
        CHECK(grinder.workingCamp());
        CHECK(w::JudgeMob(config, grinder, 0, Mob(305.0f, 100.0f, 1), false) == w::MobVerdict::NearPlayer);
        std::vector<w::PlayerRow> rows{ grinder };
        CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, 310.0f, 100.0f, 0.0f, config.nearYd));
    }
    // Pull at A, drink, walk 20 yd, pull at B: a camp spread over more than the anchor ring is still his camp, throughout.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        std::uint32_t work = 0;
        for (int second = 0; second < 5; ++second, now += 1000)
            work = clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= w::ShareMobsWorkMinMs);
        // The drink: out of combat, and he walks to the next mob while it lasts (20 yd in 4 s, then stands).
        float x = 100.0f;
        for (int second = 0; second < 6; ++second, now += 1000, x = std::min(120.0f, x + 5.0f))
        {
            work = clock.Sample(now, false, 0, 0, x, 100.0f, 0.0f, config.nearYd);
            CHECK(work >= w::ShareMobsWorkMinMs);
            w::PlayerRow walker = Player(3200, x, 100.0f);
            walker.workMs = work;
            CHECK(walker.workingCamp());
            std::vector<w::PlayerRow> rows{ walker };
            CHECK(w::SpotWorkedByPlayer(config, rows, 0, 0, x + 40.0f, 100.0f, 0.0f, config.farYd));
        }
        // The first blow at B, 20 yd from A: the same clock goes on with the time he already has.
        work = clock.Sample(now, true, 0, 0, 120.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= w::ShareMobsWorkMinMs + 6000);
        // And his next pull, 20 yd further on, is still the same camp (each pull is measured from the one before).
        now += 4000;
        work = clock.Sample(now, true, 0, 0, 140.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(work >= w::ShareMobsWorkMinMs + 6000);
    }
    // A pull more than NearYd from where he worked is another camp: the clock starts over.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        for (int second = 0; second < 5; ++second, now += 1000)
            clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        now += 2000;
        CHECK(clock.Sample(now, false, 0, 0, 180.0f, 100.0f, 0.0f, config.nearYd) >= w::ShareMobsWorkMinMs);   // walking: still his
        CHECK(clock.Sample(now + 1000, true, 0, 0, 180.0f, 100.0f, 0.0f, config.nearYd) < w::ShareMobsWorkMinMs);
    }
    // Kiting a mob 25 yd in a line inside the camp he is working (a fight he has been at for 5 s) keeps the work.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        std::uint32_t work = 0;
        for (int second = 0; second < 5; ++second, now += 1000)
            clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        float x = 100.0f;
        for (int second = 0; second < 5; ++second, now += 1000, x += 5.0f)
        {
            work = clock.Sample(now, true, 0, 0, x, 100.0f, 0.0f, config.nearYd);
            CHECK(work >= w::ShareMobsWorkMinMs);
        }
    }
    // The same kite as a FRESH clock (no work at the camp yet) is a fight on the move and counts for nothing, as a road drag.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        float x = 100.0f;
        for (int second = 0; second < 10; ++second, now += 1000, x += 8.0f)
            CHECK(clock.Sample(now, true, 0, 0, x, 100.0f, 0.0f, config.nearYd) < w::ShareMobsWorkMinMs);
    }
    // A fight that leaves the map or the instance restarts the clock.
    {
        w::WorkClock clock;
        std::uint64_t now = 100'000;
        for (int second = 0; second < 6; ++second, now += 1000)
            clock.Sample(now, true, 0, 0, 100.0f, 100.0f, 0.0f, config.nearYd);
        CHECK(clock.Sample(now, true, 1, 0, 100.0f, 100.0f, 0.0f, config.nearYd) < w::ShareMobsWorkMinMs);
    }

    // ---- the yield stamp: one step aside per cooldown, recorded by the ledger ------------------------------------------
    {
        std::uint64_t const t0 = 7'000'000;
        w::YieldLedger ledger;
        w::SpotYieldFacts facts;
        facts.worked = true;
        facts.alternative = true;
        CHECK(ledger.Last(42) == 0);
        CHECK(ledger.Leave(config, 42, facts, t0));                                      // the first step aside is allowed
        CHECK(ledger.Last(42) == t0);                                                    // ... and stamped
        CHECK(!ledger.Leave(config, 42, facts, t0 + 1000));                              // the second one a second later is not
        CHECK(!ledger.Leave(config, 42, facts, t0 + w::ShareMobsYieldCooldownMs - 1));
        CHECK(ledger.Leave(config, 42, facts, t0 + w::ShareMobsYieldCooldownMs));        // after the cooldown, again
        CHECK(ledger.Leave(config, 43, facts, t0 + 1000));                               // another bot has its own clock
        // A refusal (no other spot) leaves no stamp: the bot may leave as soon as one is free.
        w::SpotYieldFacts stuck = facts;
        stuck.alternative = false;
        CHECK(!ledger.Leave(config, 44, stuck, t0));
        CHECK(ledger.Last(44) == 0);
        CHECK(ledger.Leave(config, 44, facts, t0 + 1));
        // The would-leave question never stamps.
        CHECK(ledger.WouldLeave(config, 45, facts, t0));
        CHECK(ledger.Last(45) == 0);
        ledger.Forget(42);
        CHECK(ledger.Last(42) == 0);
        ledger.Clear();
        CHECK(ledger.Size() == 0);
    }

    // ---- a run group walking in the open world is never a pool bot of the share ------------------------------------
    // The run tooling binds each bot to its commander (a master wins: the bot stops being free) and groups it with him.
    {
        w::BotFacts runBot = PoolBot(config);
        runBot.freeBot = false;
        runBot.hasRealPlayerMaster = true;
        runBot.groupHasRealPlayer = true;
        CHECK(!w::ShareMobsApplies(runBot));
        // Each fact alone is enough.
        w::BotFacts masterOnly = PoolBot(config);
        masterOnly.hasRealPlayerMaster = true;
        CHECK(!w::ShareMobsApplies(masterOnly));
        w::BotFacts boundOnly = PoolBot(config);
        boundOnly.freeBot = false;
        CHECK(!w::ShareMobsApplies(boundOnly));
        w::BotFacts groupedOnly = PoolBot(config);
        groupedOnly.groupHasRealPlayer = true;
        CHECK(!w::ShareMobsApplies(groupedOnly));
    }

    // ---- bounded pick: the spot drop looks at a named number of points ----------------------------------------------
    CHECK(w::ShareMobsDropPointsPerPick > 0 && w::ShareMobsDropPointsPerPick <= 4096);

    // ---- anti-thrash: one yield per bot per cooldown, and only with somewhere else to go -------------------------------
    {
        std::uint64_t const t0 = 5'000'000;
        w::SpotYieldFacts facts;
        facts.worked = true;
        facts.alternative = true;
        facts.lastYieldMs = 0;
        CHECK(w::ShouldLeaveGrindSpot(config, facts, t0));
        facts.lastYieldMs = t0;
        CHECK(!w::ShouldLeaveGrindSpot(config, facts, t0 + w::ShareMobsYieldCooldownMs - 1));
        CHECK(w::ShouldLeaveGrindSpot(config, facts, t0 + w::ShareMobsYieldCooldownMs));
        // No other spot: the bot stays where it is.
        facts.lastYieldMs = 0;
        facts.alternative = false;
        CHECK(!w::ShouldLeaveGrindSpot(config, facts, t0));
        // Nobody working this spot: nothing to leave for.
        facts.alternative = true;
        facts.worked = false;
        CHECK(!w::ShouldLeaveGrindSpot(config, facts, t0));
        w::ShareMobsConfig off = config;
        off.enabled = false;
        facts.worked = true;
        CHECK(!w::ShouldLeaveGrindSpot(off, facts, t0));
    }

    // ---- bounded work: a spatial index answers the cap, never every online player --------------------------------------
    {
        // Two thousand players, one per 500-yd cell; three share the cell next to the query point.
        w::PlayerCellIndex index;
        std::uint32_t row = 0;
        for (int cx = 0; cx < 40; ++cx)
            for (int cy = 0; cy < 50; ++cy)
                index.Add(0, 0, float(cx) * 500.0f + 10.0f, float(cy) * 500.0f + 10.0f, 0.0f, row++);
        for (int i = 0; i < 3; ++i)
            index.Add(0, 0, 10.0f, 10.0f, 0.0f, row++);
        CHECK(index.Size() == 2003);

        std::vector<std::uint32_t> found;
        std::size_t const examined = index.Collect(0, 0, 10.0f, 10.0f, 0.0f, 60.0f, found);
        CHECK(found.size() == 4);                     // the cell's own player plus the three
        CHECK(examined <= 16);                         // a 3x3 cell ring, never the 2,003 rows
        CHECK(examined < 2003);
        CHECK(!index.Collect(0, 1, 10.0f, 10.0f, 0.0f, 60.0f, found) && found.empty()); // another instance: nothing

        // Six thousand more players far away: the query cost does not grow with the online count.
        for (int i = 0; i < 6000; ++i)
            index.Add(0, 0, 20000.0f + float(i % 100) * 500.0f, 20000.0f + float(i / 100) * 500.0f, 0.0f, row++);
        std::size_t const examinedMore = index.Collect(0, 0, 10.0f, 10.0f, 0.0f, 60.0f, found);
        CHECK(examinedMore == examined);
    }

    // ---- bounded sweeps: what one tick visits, and the rest carried to the next ---------------------------------------
    {
        std::size_t cursor = 0;
        std::size_t visited = 0;
        std::uint32_t ticks = 0;
        for (;;)
        {
            w::SweepWindow const window = w::NextSweep(cursor, 500, w::ShareMobsBotsPerTick);
            CHECK(window.count <= w::ShareMobsBotsPerTick);
            visited += window.count;
            cursor = window.next;
            ++ticks;
            if (window.passEnds)
                break;
            CHECK(ticks <= 500);
        }
        CHECK(ticks == 8);
        CHECK(visited == 500);

        w::SweepWindow const none = w::NextSweep(0, 0, w::ShareMobsBotsPerTick);
        CHECK(none.count == 0 && none.passEnds && none.next == 0);

        cursor = 0;
        visited = 0;
        ticks = 0;
        for (;;)
        {
            w::SweepWindow const window = w::NextSweep(cursor, 2000, w::ShareMobsPlayersPerTick);
            CHECK(window.count <= w::ShareMobsPlayersPerTick);
            visited += window.count;
            cursor = window.next;
            ++ticks;
            if (window.passEnds)
                break;
        }
        CHECK(ticks == 4);
        CHECK(visited == 2000);
    }

    if (g_fail)
    {
        std::printf("RESULT: FAIL (%d of %d checks)\n", g_fail, g_checks);
        return 1;
    }
    std::printf("RESULT: PASS (%d checks)\n", g_checks);
    return 0;
}
