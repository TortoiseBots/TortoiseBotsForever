// Standalone pure test for autonomous level-5 profession grants (forever/src/host/TbAutoProfsPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iai forever/tools/test_auto_profs.cpp -o /tmp/test_auto_profs && /tmp/test_auto_profs

#include "forever/src/host/TbAutoProfsPure.h"

#include <cstdio>
#include <set>
#include <utility>

namespace autoprofs = TortoiseBots::autoprofs;
namespace prof = TortoiseBots::prof;

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond, msg)                                                      \
    do                                                                        \
    {                                                                         \
        ++g_checks;                                                           \
        if (!(cond))                                                          \
        {                                                                     \
            ++g_failed;                                                       \
            std::printf("FAIL: %s (line %d)\n", (msg), __LINE__);             \
        }                                                                     \
    } while (0)

int main()
{
    // 1. Failing-first guard: level 4 pool bot must receive nothing.
    {
        autoprofs::AutoProfInputs in;
        in.level = 4;
        in.classId = prof::ClassWarrior;
        in.guidCounter = 100;
        in.isPoolBot = true;
        auto plan = autoprofs::PlanAutoProfessions(in);
        CHECK(plan.skillsToLearn.empty(), "level 4 pool bot gets no professions yet");
    }

    // 2. Non-pool bot (e.g. player's own alt) at level 5+ must receive nothing.
    {
        autoprofs::AutoProfInputs in;
        in.level = 10;
        in.classId = prof::ClassMage;
        in.guidCounter = 101;
        in.isPoolBot = false;
        auto plan = autoprofs::PlanAutoProfessions(in);
        CHECK(plan.skillsToLearn.empty(), "non-pool bot gets no auto professions");
    }

    // 3. Level 5 pool bot with no primaries gets 2 distinct primaries + First Aid + Cooking.
    {
        autoprofs::AutoProfInputs in;
        in.level = 5;
        in.classId = prof::ClassWarrior;
        in.guidCounter = 42;
        in.isPoolBot = true;
        auto plan = autoprofs::PlanAutoProfessions(in);
        CHECK(plan.skillsToLearn.size() == 4, "level 5 warrior gets 2 primaries + First Aid + Cooking");
        CHECK(prof::IsPrimaryProfession(plan.skillsToLearn[0]), "first is primary");
        CHECK(prof::IsPrimaryProfession(plan.skillsToLearn[1]), "second is primary");
        CHECK(plan.skillsToLearn[0] != plan.skillsToLearn[1], "two distinct primaries");
        CHECK(plan.skillsToLearn[2] == prof::SkillFirstAid, "third is First Aid");
        CHECK(plan.skillsToLearn[3] == prof::SkillCooking, "fourth is Cooking");
    }

    // 4. Bot already holding a primary is left alone for primaries, but still catches up missing secondaries.
    {
        autoprofs::AutoProfInputs in;
        in.level = 12;
        in.classId = prof::ClassHunter;
        in.guidCounter = 7;
        in.isPoolBot = true;
        in.hasPrimaryProfession = true;
        in.hasFirstAid = true;
        in.hasCooking = false;
        auto plan = autoprofs::PlanAutoProfessions(in);
        CHECK(plan.skillsToLearn.size() == 1 && plan.skillsToLearn[0] == prof::SkillCooking,
              "bot with primary + First Aid only catches up Cooking");
    }

    // 5. Pair selection is stable per guid and covers sensible pairs for every class.
    {
        std::uint8_t const classes[] = {
            prof::ClassWarrior, prof::ClassPaladin, prof::ClassHunter,
            prof::ClassRogue, prof::ClassPriest, prof::ClassShaman,
            prof::ClassMage, prof::ClassWarlock, prof::ClassDruid
        };
        for (std::uint8_t cls : classes)
        {
            std::set<std::pair<std::uint32_t, std::uint32_t>> seen;
            for (std::uint64_t g = 1; g <= 12; ++g)
            {
                auto p1 = autoprofs::PickAutoProfessionPair(cls, g);
                auto p2 = autoprofs::PickAutoProfessionPair(cls, g);
                CHECK(p1 == p2, "pair choice must be stable for same guid");
                CHECK(prof::IsPrimaryProfession(p1.first) && prof::IsPrimaryProfession(p1.second),
                      "both picked skills must be primary professions");
                CHECK(p1.first != p1.second, "picked pair must have two distinct professions");
                CHECK(autoprofs::ApprenticeSpellForSkill(p1.first) != 0 &&
                      autoprofs::ApprenticeSpellForSkill(p1.second) != 0,
                      "both picked skills must have apprentice spells");
                seen.insert(p1);
            }
            CHECK(seen.size() >= 2, "each class rolls multiple sensible pairs across guids");
        }
    }

    // 6. All 11 supported skills have non-zero apprentice spell IDs; fishing/unknown return 0.
    {
        std::uint32_t const supported[] = {
            prof::SkillFirstAid, prof::SkillCooking,
            prof::SkillBlacksmithing, prof::SkillLeatherworking, prof::SkillAlchemy,
            prof::SkillHerbalism, prof::SkillMining, prof::SkillTailoring,
            prof::SkillEngineering, prof::SkillEnchanting, prof::SkillSkinning
        };
        for (std::uint32_t sid : supported)
        {
            CHECK(autoprofs::ApprenticeSpellForSkill(sid) != 0, "supported skill has apprentice spell");
            auto const ranks = autoprofs::RankSpellsForSkill(sid);
            for (std::size_t r = 0; r < ranks.size(); ++r)
                CHECK(ranks[r] != 0, "supported skill has all 4 classic rank spells");
            CHECK(ranks[0] == autoprofs::ApprenticeSpellForSkill(sid), "rank 1 matches apprentice spell");
        }
        CHECK(autoprofs::ApprenticeSpellForSkill(prof::SkillFishing) == 0, "fishing is excluded");
        CHECK(autoprofs::ApprenticeSpellForSkill(0) == 0, "0 returns 0");
    }

    // 7. Skill step and cap mapping matches Classic 75/150/225/300 tiers.
    {
        CHECK(autoprofs::SkillStepForValue(1) == 1 && autoprofs::SkillStepCap(1) == 75, "1 -> step 1 (75)");
        CHECK(autoprofs::SkillStepForValue(75) == 1, "75 -> step 1");
        CHECK(autoprofs::SkillStepForValue(76) == 2 && autoprofs::SkillStepCap(2) == 150, "76 -> step 2 (150)");
        CHECK(autoprofs::SkillStepForValue(150) == 2, "150 -> step 2");
        CHECK(autoprofs::SkillStepForValue(151) == 3 && autoprofs::SkillStepCap(3) == 225, "151 -> step 3 (225)");
        CHECK(autoprofs::SkillStepForValue(225) == 3, "225 -> step 3");
        CHECK(autoprofs::SkillStepForValue(226) == 4 && autoprofs::SkillStepCap(4) == 300, "226 -> step 4 (300)");
        CHECK(autoprofs::SkillStepForValue(300) == 4, "300 -> step 4");
    }

    // 8. TargetSkillForLevel stays in [4*level, 5*level] (capped at 300), is stable per guid+skill, and rises monotonically.
    {
        for (std::uint64_t g = 1; g <= 25; ++g)
        {
            std::uint16_t prev = 0;
            for (std::uint32_t lvl = 5; lvl <= 60; ++lvl)
            {
                std::uint16_t const v1 = autoprofs::TargetSkillForLevel(lvl, g, prof::SkillBlacksmithing);
                std::uint16_t const v2 = autoprofs::TargetSkillForLevel(lvl, g, prof::SkillBlacksmithing);
                CHECK(v1 == v2, "target skill must be deterministic for same guid+skill+level");
                CHECK(v1 >= lvl * 4 && v1 <= lvl * 5 && v1 <= 300, "target skill stays in [4*lvl, 5*lvl]");
                CHECK(v1 >= prev, "target skill rises monotonically with level");
                prev = v1;
            }
        }
        CHECK(autoprofs::TargetSkillForLevel(70, 42, prof::SkillMining) <= 300, "target skill caps at 300 above level 60");
    }

    // 9. PlanSkillGrowth upgrades a level-60 bot stuck at 1/75 to Artisan (step 4, max 300, value 240..300)
    //    and never lowers an already-higher skill.
    {
        autoprofs::SkillGrowthInputs in;
        in.level = 60;
        in.guidCounter = 8998;
        in.skillId = prof::SkillBlacksmithing;
        in.currentValue = 1;
        in.currentMax = 75;
        in.currentStep = 1;
        auto const plan = autoprofs::PlanSkillGrowth(in);
        CHECK(plan.needsUpdate, "level 60 bot at 1/75 needs growth");
        CHECK(plan.newValue >= 240 && plan.newValue <= 300, "level 60 skill value in 240..300");
        CHECK(plan.newMax == 300 && plan.newStep == 4, "level 60 reaches Artisan step 4 / max 300");

        // Second pass at same level with updated values is a no-op.
        in.currentValue = plan.newValue;
        in.currentMax = plan.newMax;
        in.currentStep = plan.newStep;
        auto const repeat = autoprofs::PlanSkillGrowth(in);
        CHECK(!repeat.needsUpdate, "repeated sync at same level is a no-op");

        // Never lowers an already-higher earned skill (e.g. level 20 bot with 140/150).
        autoprofs::SkillGrowthInputs high;
        high.level = 20;
        high.guidCounter = 5;
        high.skillId = prof::SkillHerbalism;
        high.currentValue = 140;
        high.currentMax = 150;
        high.currentStep = 2;
        auto const keep = autoprofs::PlanSkillGrowth(high);
        CHECK(!keep.needsUpdate && keep.newValue == 140 && keep.newMax == 150 && keep.newStep == 2,
              "never lowers earned skill value, max, or step");

        // Unsupported skill returns no update.
        autoprofs::SkillGrowthInputs bad;
        bad.level = 60;
        bad.skillId = prof::SkillFishing;
        CHECK(!autoprofs::PlanSkillGrowth(bad).needsUpdate, "unsupported skill is skipped");
    }

    // 10. Classic skill line tier filter and recipe eligibility gate.
    {
        CHECK(autoprofs::IsClassicSkillLineTier(0, 0), "top-level skill line is classic");
        CHECK(autoprofs::IsClassicSkillLineTier(129, 0), "child line with tier 0 is classic");
        CHECK(autoprofs::IsClassicSkillLineTier(164, 4), "child line with tier 4 (Classic) is classic");
        CHECK(!autoprofs::IsClassicSkillLineTier(164, 5), "child line with tier 5 (Outland) is rejected");
        CHECK(!autoprofs::IsClassicSkillLineTier(164, 6), "child line with tier 6 (Northrend) is rejected");

        CHECK(autoprofs::CanAutoLearnRecipe(100, 20, 100, 0), "exact skill match is learnable");
        CHECK(!autoprofs::CanAutoLearnRecipe(99, 20, 100, 0), "below required skill is blocked");
        CHECK(!autoprofs::CanAutoLearnRecipe(250, 30, 200, 35), "below required level is blocked");
        CHECK(!autoprofs::CanAutoLearnRecipe(300, 60, 301, 0), "post-classic reqSkill > 300 is blocked");
        CHECK(!autoprofs::CanAutoLearnRecipe(300, 60, 275, 65), "post-classic reqLevel > 60 is blocked");
    }

    if (g_failed != 0)
    {
        std::printf("FAILED: %d/%d checks\n", g_failed, g_checks);
        return 1;
    }
    std::printf("PASS: %d/%d checks\n", g_checks, g_checks);
    return 0;
}
