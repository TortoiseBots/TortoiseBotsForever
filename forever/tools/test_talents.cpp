// Standalone unit tests for forever/src/host/TbTalentsPure.h.
#include "forever/src/host/TbTalentsPure.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <unordered_map>

using namespace TortoiseBots::talents;

int main()
{
    int fails = 0;
    auto check = [&](bool cond, char const* msg)
    {
        if (!cond)
        {
            std::printf("FAIL: %s\n", msg);
            ++fails;
        }
    };

    // 1. All 9 classes x 3 tabs have non-empty builds.
    uint8_t const classes[] = { 1, 2, 3, 4, 5, 7, 8, 9, 11 };
    for (uint8_t cls : classes)
    {
        for (int tab = 0; tab < 3; ++tab)
        {
            if (BuildStepCount(cls, tab) == 0)
            {
                std::printf("FAIL: class %u tab %d has 0 build steps\n", unsigned(cls), tab);
                ++fails;
            }
        }
    }

    // 2. Forced spec (.tb spec) always wins, even if points are spent elsewhere.
    check(PickSpecTabForBot(1, 100, 2, 10, 0, 0) == 2, "forced spec overrides spent points");
    check(PickSpecTabForBot(8, 100, 0, 0, 0, 0) == 0, "forced spec overrides fresh pick");

    // 3. Once points are spent (and no override), keep the tab with most points.
    check(PickSpecTabForBot(1, 100, -1, 5, 0, 0) == 0, "spent tab 0 kept");
    check(PickSpecTabForBot(1, 100, -1, 2, 10, 0) == 1, "spent tab 1 kept");
    check(PickSpecTabForBot(1, 100, -1, 0, 0, 1) == 2, "spent tab 2 kept");

    // 4. Fresh bot (0 spent, no override) gets a deterministic tab in 0..2, and varies across guids.
    for (uint8_t cls : classes)
    {
        int const p1 = PickSpecTabForBot(cls, 42, -1, 0, 0, 0);
        int const p2 = PickSpecTabForBot(cls, 42, -1, 0, 0, 0);
        check(p1 >= 0 && p1 <= 2 && p1 == p2, "fresh pick is deterministic and in 0..2");

        std::set<int> seen;
        for (uint32_t g = 1; g <= 200; ++g)
            seen.insert(PickSpecTabForBot(cls, g, -1, 0, 0, 0));
        check(seen.size() == 3, "fresh pick covers all 3 tabs across 200 guids");
    }

    // 4b. The pool's census spec roll (TortoiseBots.Pool.CensusSpec): 1000 guids per class land within 3
    // percentage points of the live spec share (spec-population.csv, per mille in kCensusSpecWeights).
    for (uint8_t cls : classes)
    {
        int counts[3] = {};
        for (uint32_t g = 1; g <= 1000; ++g)
        {
            int const tab = PickSpecTabForBot(cls, g, -1, 0, 0, 0, true);
            if (tab >= 0 && tab <= 2)
                ++counts[tab];
        }
        for (int tab = 0; tab < 3; ++tab)
        {
            double const expected = CensusSpecSharePm(cls, tab) / 10.0;
            double const got = counts[tab] / 10.0;
            check(counts[tab] > 0, "census spec roll reaches every tab");
            if (std::fabs(got - expected) > 3.0)
                std::printf("FAIL: class %u tab %d: pool %.1f%% census %.1f%%\n", unsigned(cls), tab, got, expected);
            check(std::fabs(got - expected) <= 3.0, "census spec roll within 3 points of the file");
        }
    }

    // 5. PlanNextSteps for Warrior Arms (class 1, tab 0) produces single-point steps in build order.
    {
        std::unordered_map<uint32_t, uint8_t> empty;
        auto steps = PlanNextSteps(1, 0, empty);
        check(steps.size() == 51, "warrior arms has 51 single-point steps");
        if (steps.size() >= 9)
        {
            // Improved Rend 127 x3, Deflection 130 x3, Improved Overpower 131 x2, then Improved Tactical Mastery
            // 641 (talent-builds.csv: the order follows the level-group picks of real players).
            for (int i = 0; i < 3; ++i)
                check(steps[i] == 127, "arms first 3 points are 127");
            for (int i = 3; i < 6; ++i)
                check(steps[i] == 130, "arms next 3 points are 130");
            for (int i = 6; i < 8; ++i)
                check(steps[i] == 131, "arms next 2 points are 131");
            check(steps[8] == 641, "arms 9th point is 641");
        }

        // Partial progress: 3 points already in 127 -> next 3 should be 130, then 131.
        std::unordered_map<uint32_t, uint8_t> partial = { { 127, 3 } };
        auto rem = PlanNextSteps(1, 0, partial);
        check(rem.size() == 48, "partial progress leaves 48 steps");
        if (rem.size() >= 4)
        {
            check(rem[0] == 130 && rem[1] == 130 && rem[2] == 130 && rem[3] == 131,
                "partial progress resumes after the filled step");
        }
    }

    // 5b. Every class and tab spends exactly 51 points at level 60.
    for (uint8_t cls : classes)
        for (int tab = 0; tab < 3; ++tab)
            if (PlanNextSteps(cls, tab, {}).size() != 51)
            {
                std::printf("FAIL: class %u tab %d does not plan 51 points\n", unsigned(cls), tab);
                ++fails;
            }

    // 5c. A Forever-only talent is named by its trait node ID (Weaponmaster, node 105944, warrior arms), and its
    //     progress is read under that ID.
    {
        check(IsTraitNodeStepId(105944) && !IsTraitNodeStepId(641), "node ids and Talent.db2 ids are told apart");
        auto steps = PlanNextSteps(1, 0, {});
        check(std::count(steps.begin(), steps.end(), 105944u) == 5, "arms plans 5 points of Weaponmaster by node id");
        std::unordered_map<uint32_t, uint8_t> done = { { 105944, 5 } };
        auto rem = PlanNextSteps(1, 0, done);
        check(std::count(rem.begin(), rem.end(), 105944u) == 0, "a filled node-id step is not planned again");
    }

    // 5d. A feral druid tank spends on the bear build (Wowhead Forever "Mono Bear"); the feral build is the cat's. They differ
    //     in four talents: the bear takes Thick Hide 3/3 and one Blood Frenzy rank, the cat a second Blood Frenzy rank,
    //     Predatory Discipline and Shifting Power. Both take Feral Instinct 3/3, neither takes Furor.
    auto has = [](std::vector<uint32_t> const& v, uint32_t id) { return uint32_t(std::count(v.begin(), v.end(), id)); };
    std::vector<uint32_t> const bear = PlanNextSteps(11, 1, {}, kBuildVariantTank);
    std::vector<uint32_t> const cat = PlanNextSteps(11, 1, {});
    {
        check(BuildVariantFor(11, 1, true) == kBuildVariantTank, "a feral druid tank takes the tank build");
        check(BuildVariantFor(11, 1, false) == 0, "a feral cat keeps the feral build");
        check(BuildVariantFor(11, 2, true) == 0 && BuildVariantFor(1, 2, true) == 0 && BuildVariantFor(2, 1, true) == 0,
            "a resto druid, a warrior and a paladin keep their tab's build whatever their role");
        check(bear.size() == 51 && cat.size() == 51, "the bear and the cat build each spend 51 points");
        check(has(bear, 794) == 3 && has(cat, 794) == 0, "Thick Hide: bear 3/3, cat none");
        check(has(bear, 801) == 1 && has(cat, 801) == 2, "Blood Frenzy: bear 1, cat 2");
        check(has(cat, 104951) == 1 && has(cat, 113563) == 1 && has(bear, 104951) == 0 && has(bear, 113563) == 0,
            "Predatory Discipline and Shifting Power: cat only");
        check(has(bear, 799) == 3 && has(cat, 799) == 3, "both builds take Feral Instinct 3/3");
        check(has(bear, 822) == 0 && has(cat, 822) == 0, "neither build takes Furor");
        check(has(bear, 104949) == 1 && has(bear, 104956) == 1, "the bear takes Lacerate and Primal Bite");
        check(PlanNextSteps(1, 2, {}, kBuildVariantTank) == PlanNextSteps(1, 2, {}),
            "a variant the table has no rows for falls back to the tab's own build");
        // Points spent at a low level: the first 13 go to Ferocity, Feral Swiftness, Thick Hide and Feral Charge (row gates).
        std::vector<uint32_t> first(bear.begin(), bear.begin() + 13);
        check(has(first, 796) == 5 && has(first, 794) == 3 && has(first, 104944) == 1, "a level 22 bear has Thick Hide");
    }

    // 5e. Which build a feral druid spends on (PickBuildVariant): the points already spent decide, the bot's own lasting role
    //     only when they do not. The model keeps the two role stores the host has: `stored` (PlayerbotAIStorage forced role:
    //     a hire, `.bot role`/`.tb role`, and also every temporary write: a run's start and end, #331's extra tank set dps, the
    //     group finder, the LFG fill and the bot LFG setting a role and clearing it) and `lasting` (written only by a hire and
    //     `.bot role`/`.tb role`). The spend reads `lasting` only (TbTalents.cpp LastingTankRole, pinned by
    //     test_talents_wiring.py); both stores are memory only and empty after a restart. One sync per level, as the level hook.
    {
        using Ranks = std::unordered_map<uint32_t, uint8_t>;
        struct Druid
        {
            int level = 10;
            Ranks ranks;
            int spent = 0;
            uint8_t stored = 0;
            uint8_t lasting = 0;
        };
        auto sync = [&](Druid& d)   // ApplyTalents' plan part for tab 1, every planned point valid
        {
            uint8_t const variant = PickBuildVariant(11, 1, d.lasting == 1, d.ranks);
            for (uint32_t id : PlanNextSteps(11, 1, d.ranks, variant))
            {
                if (d.spent >= d.level - 9)
                    break;
                ++d.ranks[id];
                ++d.spent;
            }
        };
        auto levelTo = [&](Druid& d, int level)
        {
            while (d.level < level)
            {
                ++d.level;
                sync(d);
            }
        };
        auto reset = [&](Druid& d)   // `.bot talents reset`: the respec picks from the lasting role, else the old points
        {
            uint8_t const variant = PickBuildVariantForRespec(11, 1, d.lasting, d.ranks);
            d.ranks.clear();
            d.spent = 0;
            for (uint32_t id : PlanNextSteps(11, 1, d.ranks, variant))
            {
                if (d.spent >= d.level - 9)
                    break;
                ++d.ranks[id];
                ++d.spent;
            }
        };
        auto ranksOf = [](std::vector<uint32_t> const& build)
        {
            Ranks r;
            for (uint32_t id : build)
                ++r[id];
            return r;
        };
        Ranks const catRanks = ranksOf(cat), bearRanks = ranksOf(bear);
        auto hire = [](uint8_t role) { Druid d; d.stored = d.lasting = role; return d; };

        // A level-up while holding a temporary tank role does not mix trees (the review's case).
        {   // The group finder / LFG fill takes a pool cat as its tank at 40; it gains two levels in the dungeon and is released.
            Druid d;
            levelTo(d, 40);
            d.stored = 1;   // h3::SetBotRole(bot, tank): temporary
            levelTo(d, 42);
            check(d.ranks.count(794) == 0, "a level-up as an LFG fill's tank spends no bear talent");
            d.stored = 0;   // h3::SetBotRole(bot, 0) at the release
            levelTo(d, 60);
            check(d.ranks == catRanks, "a cat that tanked a dungeon fill while levelling ends with the cat build");
        }
        {   // `.tb run start <druid>` names an automatic-role cat as the run's tank at 30; the run's end restores the role.
            Druid d;
            levelTo(d, 30);
            d.stored = 1;
            levelTo(d, 31);
            d.stored = 0;
            levelTo(d, 60);
            check(d.ranks == catRanks, "a cat named a run's tank for a level ends with the cat build");
        }
        {   // #331: a run sets a hired bear dps for three levels (another member is the tank), then puts tank back.
            Druid d = hire(1);
            levelTo(d, 35);
            d.stored = 3;
            levelTo(d, 38);
            d.stored = 1;
            levelTo(d, 60);
            check(d.ranks == bearRanks, "a bear a run set dps for three levels ends with the bear build");
        }
        {   // `.bot talents <cat> reset` while a fill holds it as tank re-spends the cat build.
            Druid d;
            levelTo(d, 50);
            d.stored = 1;
            reset(d);
            check(d.ranks.count(794) == 0 && d.spent == 41, "a reset during a fill's tank window re-spends the cat build");
        }

        // A restart empties both stores (a hire does not survive one: its character is deleted; a pool bot or an alt given
        // `.bot role` does): the points already spent keep the bot on its build.
        {
            Druid d = hire(1);
            levelTo(d, 20);   // Thick Hide is in by points 8-10 (level 17-19)
            d.stored = d.lasting = 0;
            levelTo(d, 60);
            check(d.ranks == bearRanks, "a bear ordered tank keeps the bear build after a restart from level 20");
        }
        {   // Before level 17 the two builds have spent the same talents (Ferocity, Feral Swiftness): nothing tells them apart, so
            // a bear whose role the restart dropped levels as a cat, as its kit then fights, until a role order. The build stays whole.
            Druid d = hire(1);
            levelTo(d, 15);
            d.stored = d.lasting = 0;
            levelTo(d, 60);
            check(d.ranks == catRanks, "a bear whose role a restart dropped at 15 levels on one whole build (the cat's), never both");
        }

        // The bot's own role changes (`.bot role <cat> tank`): kept on the cat build until a reset, then the bear build whole.
        {
            Druid d;
            levelTo(d, 40);
            d.stored = d.lasting = 1;
            levelTo(d, 45);
            check(d.ranks.count(794) == 0, "`.bot role tank` on a levelled cat adds no bear talent at the next level-ups");
            levelTo(d, 60);
            check(d.ranks == catRanks, "a cat ordered tank without a reset keeps the cat build whole");
            reset(d);
            check(d.ranks == bearRanks, "after `.bot talents reset` it is a whole bear");
        }
        {   // At a low level, with only shared talents spent, the bot's own new role picks at once.
            Druid d;
            levelTo(d, 14);
            d.stored = d.lasting = 1;
            levelTo(d, 60);
            check(d.ranks == bearRanks, "a cat ordered tank at 14 (only shared talents spent) levels as a whole bear");
        }

        // A respec after a restart (the role store empty): the old points pick, so a bear stays a bear and a cat a cat.
        {
            Druid d = hire(1);
            levelTo(d, 40);
            d.stored = d.lasting = 0;
            reset(d);
            check(d.ranks.count(794) == 1 && d.ranks.count(104951) == 0, "a bear's `.bot talents reset` after a restart re-spends the bear build");
            Druid c;
            levelTo(c, 40);
            reset(c);
            check(c.ranks.count(794) == 0, "a cat's reset with no own role re-spends the cat build");
        }
        {   // A bear whose owner orders it dps (`.bot role <bot> cat`) and resets: the own role picks, a whole cat.
            Druid d = hire(1);
            levelTo(d, 60);
            d.stored = d.lasting = 4;
            reset(d);
            check(d.ranks == catRanks, "a bear ordered cat and reset is a whole cat");
        }

        // The rule itself: build-only ranks decide, shared ranks do not, a tie falls back to the lasting role.
        check(PickBuildVariant(11, 1, false, {}) == 0 && PickBuildVariant(11, 1, true, {}) == kBuildVariantTank,
            "no points: the lasting role picks");
        check(PickBuildVariant(11, 1, false, { { 794, 1 } }) == kBuildVariantTank, "one Thick Hide rank: bear, whatever the role");
        check(PickBuildVariant(11, 1, true, { { 113563, 1 } }) == 0, "Shifting Power: cat, whatever the role");
        check(PickBuildVariant(11, 1, true, { { 801, 2 } }) == 0 && PickBuildVariant(11, 1, false, { { 801, 1 } }) == 0,
            "a second Blood Frenzy rank is the cat's; the first is shared");
        check(PickBuildVariant(11, 1, true, { { 796, 5 }, { 799, 3 }, { 807, 2 } }) == kBuildVariantTank,
            "shared ranks (Ferocity, Feral Instinct, Feral Swiftness) leave it to the lasting role");
        check(PickBuildVariant(11, 1, false, { { 794, 3 }, { 104951, 1 } }) == kBuildVariantTank,
            "a mixed bot follows the side with more build-only ranks");
        check(PickBuildVariant(11, 1, true, { { 794, 1 }, { 104951, 1 }, { 113563, 1 } }) == 0,
            "Thick Hide 1 against Predatory Discipline and Shifting Power: the cat side has more, whatever the role");
        check(PickBuildVariant(11, 1, true, { { 794, 1 }, { 104951, 1 } }) == kBuildVariantTank &&
            PickBuildVariant(11, 1, false, { { 794, 1 }, { 104951, 1 } }) == 0, "a tie falls back to the lasting role");
        check(PickBuildVariant(11, 2, true, {}) == 0 && PickBuildVariant(1, 2, true, {}) == 0 && PickBuildVariant(2, 1, true, {}) == 0,
            "a tab with one build ignores the role");
    }

    // 5g. A bot's own role picks its tree when its points do not (none spent, or a respec): every fresh druid ordered `.bot role
    //     <bot> tank` (the bare role word drops the forced tab) spends the bear build on Feral, whatever its guid rolls; a warrior
    //     tank Protection, a healer its healing tree. A role with no one tree of its own (damage) keeps the roll.
    {
        unsigned bear = 0, protection = 0;
        for (uint32_t guid = 1; guid <= 1000; ++guid)
        {
            int const tab = PickSpecTabForBot(11, guid, -1, 0, 0, 0, false, RoleTreeTab(11, 1));
            bear += PickBuildVariant(11, tab, true, {}) == kBuildVariantTank;
            protection += PickSpecTabForBot(1, guid, -1, 0, 0, 0, true, RoleTreeTab(1, 1)) == 2;
        }
        check(bear == 1000, "every fresh druid with its own tank role spends the bear build");
        check(protection == 1000, "every fresh warrior with its own tank role spends Protection");
        check(RoleTreeTab(2, 1) == 1 && RoleTreeTab(2, 2) == 0 && RoleTreeTab(11, 2) == 2 && RoleTreeTab(5, 2) == 1 && RoleTreeTab(7, 2) == 2,
            "paladin tank Protection, paladin healer Holy, druid healer Restoration, priest healer Holy, shaman healer Restoration");
        check(RoleTreeTab(11, 4) == -1 && RoleTreeTab(11, 0) == -1 && RoleTreeTab(7, 1) == -1 && RoleTreeTab(8, 2) == -1,
            "damage, none, a shaman tank and a mage healer have no tree of their own");
        check(PickSpecTabForBot(11, 7, -1, 0, 0, 20, false, 1) == 2, "a druid's points keep its tree at a level-up whatever its role");
        check(PickSpecTabForBot(11, 7, -1, 0, 0, 20, false, 1, true) == 1, "a respec takes its own role's tree over the old points");
        check(PickSpecTabForBot(11, 7, 2, 0, 20, 0, false, 1, true) == 2, "a forced tab (a spec word) wins over the role's tree");
        check(PickSpecTabForBot(11, 7, -1, 0, 20, 0, false, -1, true) == 1, "a respec with no role tree keeps the old points' tree");
    }

    // 5f. The startup self-check's totals: every class's three tab builds come to 3 x 51 ranks, the druid's bear counted apart.
    for (uint8_t cls : classes)
    {
        unsigned own = 0, other = 0;
        for (TalentStep const& step : kBuildSteps)
            if (step.classId == cls)
                (step.variant ? other : own) += step.ranks;
        check(own == 153, "every class's three tab builds come to 153 ranks");
        check(other == (cls == 11 ? 51u : 0u), "only the druid has a second build (the bear's 51 ranks)");
    }

    // 6. SpecName returns known names and "none" for unset/out-of-range tab.
    check(std::string(SpecName(1, 2)) == "protection", "warrior tab 2 is protection");
    check(std::string(SpecName(5, 1)) == "holy", "priest tab 1 is holy");
    check(std::string(SpecName(3, -1)) == "none", "unset tab -1 is none");
    check(std::string(SpecName(1, 3)) == "none", "out-of-range tab 3 is none");

    // 7. Classic 1.60.1 Talent.db2 leaves ClassID=0; TalentMatchesClass accepts 0 or exact class.
    check(TalentMatchesClass(0, 1), "ClassID=0 matches warrior");
    check(TalentMatchesClass(0, 11), "ClassID=0 matches druid");
    check(TalentMatchesClass(1, 1), "ClassID=1 matches warrior");
    check(!TalentMatchesClass(2, 1), "ClassID=2 does not match warrior");

    // 8. Fallback ordering puts mainTab first, then other tabs, each in row order (posY asc, posX asc),
    //    and filters out invalid tabs or zero-rank/invalid nodes.
    {
        std::vector<FallbackNode> nodes = {
            { 10, 100, 5, 200, 600, 0 }, // tab 0, row 1
            { 11, 101, 5, 100,   0, 0 }, // tab 0, row 0
            { 20, 200, 3, 100, 600, 1 }, // tab 1, row 1
            { 21, 201, 5, 300,   0, 1 }, // tab 1, row 0, right
            { 22, 202, 5, 100,   0, 1 }, // tab 1, row 0, left
            { 30, 300, 5, 100,   0, 2 }, // tab 2, row 0
            { 99, 999, 5, 100,   0, -1 }, // invalid tab (hidden)
            { 98, 998, 0, 100,   0, 1 }, // 0 maxRanks
        };
        auto ordered = OrderFallbackNodes(nodes, 1);
        check(ordered.size() == 6, "fallback filters invalid tab and 0 maxRanks");
        if (ordered.size() == 6)
        {
            check(ordered[0].traitNodeId == 22, "mainTab row 0 left first");
            check(ordered[1].traitNodeId == 21, "mainTab row 0 right second");
            check(ordered[2].traitNodeId == 20, "mainTab row 1 third");
            check(ordered[3].traitNodeId == 11, "other tab 0 row 0 fourth");
            check(ordered[4].traitNodeId == 10, "other tab 0 row 1 fifth");
            check(ordered[5].traitNodeId == 30, "other tab 2 row 0 sixth");
        }
    }

    // 9. A respec keeps the class-granted ranks only; the spent entries leave the config list.
    //    The core checks every entry it is handed, rank 0 included: its row's spent-points gate (TraitCond type
    //    Available with SpentAmountRequired) must be met and its parent edges (TraitEdge) need a filled parent, so a
    //    rank-0 copy of a spent build is rejected and no point can be re-spent. Player::HandleTraitsCommitConfig
    //    erases an entry committed at rank 0 for the same reason.
    {
        struct Row
        {
            int32_t node;
            int32_t rank;
            int32_t granted;
            int32_t maxRank;
            int32_t gate;
            int32_t parent;
        };
        // TraitMgr::ValidateConfig over this small tree: total spent is the sum of ranks; a gate above it fails the
        // entry, and an entry with a parent needs that parent filled (rank + granted == maxRank).
        auto coreAccepts = [](std::vector<Row> const& entries) -> bool
        {
            int32_t spent = 0;
            for (Row const& e : entries)
                spent += e.rank;
            for (Row const& e : entries)
            {
                if (e.gate > spent)
                    return false;
                if (e.parent)
                {
                    auto p = std::find_if(entries.begin(), entries.end(), [&](Row const& o) { return o.node == e.parent; });
                    if (p == entries.end() || p->rank + p->granted < p->maxRank)
                        return false;
                }
            }
            return true;
        };
        auto resetEntries = [](std::vector<Row> const& entries)
        {
            std::vector<Row> kept;
            for (Row const& e : entries)
                if (RespecKeepsEntry(e.granted))
                    kept.push_back({ e.node, 0, e.granted, e.maxRank, e.gate, e.parent });
            return kept;
        };

        check(!RespecKeepsEntry(0), "a respec drops an entry with no granted ranks");
        check(RespecKeepsEntry(2), "a respec keeps a class-granted entry");

        // A two-row tree, fully spent: 5 in the ungated root and 5 behind a 5-point row gate.
        std::vector<Row> const build = { { 101, 5, 0, 5, 0, 0 }, { 102, 5, 0, 5, 5, 101 } };
        check(coreAccepts(build), "the fully spent build itself passes");

        std::vector<Row> zeroed = build; // what the first cut did: keep every entry and drop its rank
        for (Row& e : zeroed)
            e.rank = 0;
        check(!coreAccepts(zeroed), "rank-0 entries are still checked: the gate and the parent reject the config");

        std::vector<Row> const fresh = resetEntries(build);
        check(fresh.empty(), "no granted entries, so the respec starts from an empty list");
        check(coreAccepts(fresh), "the emptied config passes, so the build can be re-spent");

        Row const grantedRoot = { 103, 0, 1, 1, 0, 0 };
        std::vector<Row> const withGrant = resetEntries({ build[0], build[1], grantedRoot });
        check(withGrant.size() == 1 && withGrant[0].node == 103 && withGrant[0].rank == 0,
              "only the granted entry is kept, at rank 0");
        check(coreAccepts(withGrant), "the granted entry alone passes");
    }

    // A role hire's starting tree (`.bot hire paladin tank`): the sync spends into it whatever spends first and however late, the
    // kit never sees it as a forced tab, and a spec the owner forces wins. The model spends each point into the picked tab (every
    // build keeps its own tree ahead from its first point: forever/data/waterys/talent-builds.csv against talent-trees-70959.csv).
    {
        struct Bot
        {
            uint8_t cls;
            uint32_t guid;
            int level = 1;
            int forced = -1;
            int roleTree = -1;
            int counts[3] = { 0, 0, 0 };
        };
        auto sync = [](Bot& b, bool enabled) {
            if (!enabled || b.level < 10)
                return;
            int const tab = PickSpecTabForBot(b.cls, b.guid,
                SpendForcedTab(b.forced, b.roleTree, b.counts[0], b.counts[1], b.counts[2]), b.counts[0], b.counts[1], b.counts[2]);
            int const spent = b.counts[0] + b.counts[1] + b.counts[2];
            if (b.level - 9 <= spent)
                return;
            b.counts[tab] += (b.level - 9) - spent;
            if (RoleTreeDone(b.forced, b.roleTree, b.counts[0], b.counts[1], b.counts[2]))
                b.roleTree = -1;
        };
        auto levelTo = [&](Bot& b, int level, bool enabled) {
            while (b.level < level)
            {
                ++b.level;
                sync(b, enabled);
            }
        };
        auto leader = [](Bot const& b) {
            int best = 0;
            for (int i = 1; i < 3; ++i)
                if (b.counts[i] > b.counts[best])
                    best = i;
            return best;
        };
        bool lowOk = true, laterOk = true, cmdOk = true, highOk = true, ownerOk = true;
        for (uint32_t guid = 1; guid <= 1000; ++guid)
        {
            // Hired at 5, levelled to 20: the level-10 sync is the first spend.
            Bot low{ 2, guid };
            low.roleTree = 1;
            levelTo(low, 5, true);
            sync(low, true);
            levelTo(low, 20, true);
            lowOk = lowOk && low.counts[1] == 11 && low.roleTree == -1;
            // Priest healer (Holy) hired at 9, levelled to 30.
            Bot later{ 5, guid };
            later.roleTree = 1;
            levelTo(later, 9, true);
            levelTo(later, 30, true);
            laterOk = laterOk && leader(later) == 1;
            // Automatic talents off: the owner's `.bot talents` at 40 is the first spend.
            Bot cmd{ 2, guid };
            cmd.roleTree = 1;
            levelTo(cmd, 40, false);
            sync(cmd, true);
            cmdOk = cmdOk && cmd.counts[1] == 31;
            // Hired at 40, levelled to 60: the tree holds once the role tree is forgotten.
            Bot high{ 2, guid };
            high.roleTree = 1;
            levelTo(high, 40, true);
            levelTo(high, 60, true);
            highOk = highOk && high.counts[1] == 51;
            // The owner forces Retribution before the first spend: the forced tab wins and the role tree is dropped.
            Bot owner{ 2, guid };
            owner.roleTree = 1;
            owner.forced = 2;
            levelTo(owner, 12, true);
            ownerOk = ownerOk && owner.counts[2] == 3 && owner.roleTree == -1;
        }
        check(lowOk, "a role hire made below 10 spends its first points in the role tree at 10");
        check(laterOk, "a priest healer hired at 9 is still Holy at 30");
        check(cmdOk, "with automatic talents off, `.bot talents` spends into the role tree");
        check(highOk, "a role hire made at 40 stays in its tree to 60");
        check(ownerOk, "a forced spec beats the role tree");
        check(SpendForcedTab(-1, 1, 0, 0, 0) == 1, "no points: the role tree");
        check(SpendForcedTab(-1, 1, 3, 0, 0) == 1, "points elsewhere only: still the role tree");
        check(SpendForcedTab(-1, 1, 0, 1, 0) == -1, "a point in the role tree: the points decide");
        check(SpendForcedTab(2, 1, 0, 0, 0) == 2, "a forced tab beats the role tree");
        check(SpendForcedTab(-1, -1, 0, 0, 0) == -1, "no role tree: the guid pick");
        check(!RoleTreeDone(-1, 1, 5, 0, 0) && RoleTreeDone(-1, 1, 0, 1, 0) && RoleTreeDone(0, 1, 0, 0, 0) && RoleTreeDone(-1, -1, 0, 0, 0),
              "the role tree is dropped once it holds a point or a tab is forced");
    }

    // The two role mechanisms where they disagree: a role hire's starting tree (SpendForcedTab, the forced argument) wins the first
    // spend even over a respec; once RoleTreeDone clears it, the bot's lasting role (RoleTreeTab, roleTab) steers later spends and respecs.
    {
        auto pick = [](uint8_t cls, int roleTree, int lasting, int c0, int c1, int c2, bool respec) {
            return PickSpecTabForBot(cls, 77, SpendForcedTab(-1, roleTree, c0, c1, c2), c0, c1, c2, false, RoleTreeTab(cls, uint8_t(lasting)),
                respec);
        };
        // A paladin hired `healer` (Holy, tab 0) whose lasting role now reads tank (Protection, tab 1).
        check(pick(2, 0, 1, 0, 0, 0, false) == 0, "fresh hire: the starting tree beats the lasting role");
        check(pick(2, 0, 1, 0, 0, 0, true) == 0, "fresh hire: a respec before its first point still takes the starting tree");
        check(RoleTreeDone(-1, 0, 1, 0, 0) && pick(2, -1, 1, 1, 0, 0, false) == 0, "once it holds a point the points keep the build");
        check(pick(2, -1, 1, 4, 0, 0, true) == 1, "after RoleTreeDone, a respec takes the lasting role's tree");
        check(pick(2, -1, 1, 0, 0, 0, false) == 1, "after RoleTreeDone with no points, the lasting role picks the tree");
        // A druid hired `tank` (Feral, tab 1) then made a healer: the same order.
        check(pick(11, 1, 2, 0, 0, 0, true) == 1, "druid tank hire: the starting tree wins the first spend");
        check(pick(11, -1, 2, 0, 12, 0, true) == 2, "druid after RoleTreeDone: a respec follows the lasting healer role");
        check(pick(11, -1, 2, 0, 12, 0, false) == 1, "druid after RoleTreeDone: a plain spend keeps the points' tree");
        // A shaman has a tree for a healer only: a tank role leaves the starting tree and the points in charge.
        check(pick(7, 2, 1, 0, 0, 0, false) == 2 && pick(7, -1, 1, 0, 0, 9, true) == 2, "shaman tank role: no lasting tree, the roll/points rule");
    }

    if (fails == 0)
        std::printf("PASS: test_talents (all checks passed)\n");
    else
        std::printf("FAIL: test_talents (%d failed)\n", fails);
    return fails ? 1 : 0;
}
