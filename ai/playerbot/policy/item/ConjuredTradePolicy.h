#pragma once

#include <cstdint>

// Conjured trade service: which food, water or healthstone a mage or warlock
// bot puts in an empty trade window opened by a real player.
//
// Pure tables and rules. The rank ids and required levels are the live realm's
// item data (Conjured Muffin 5349 needs level 1, Conjured Bread 1113 level 5,
// and so on; Minor Healthstone 5512 level 1). The world-facing side lives in
// forever/src/host/TbAddonTrade.cpp: it reads the spellbook, the trader's level
// and bags, creates the items and fills the trade slots, so the standalone test
// never links the server.

namespace ai
{
    struct ConjuredRankRow
    {
        uint32_t spellId = 0;
        uint32_t itemId = 0;
        uint32_t traderLevel = 0;
    };

    // Mage Conjure Food ranks 1-7. traderLevel is the created item's
    // required_level.
    inline constexpr ConjuredRankRow kConjureFoodRanks[] =
    {
        { 587, 5349, 1 },
        { 597, 1113, 5 },
        { 990, 1114, 15 },
        { 6129, 1487, 25 },
        { 10144, 8075, 35 },
        { 10145, 8076, 45 },
        { 28612, 22895, 55 },
    };

    // Mage Conjure Water ranks 1-7, same layout.
    inline constexpr ConjuredRankRow kConjureWaterRanks[] =
    {
        { 5504, 5350, 1 },
        { 5505, 2288, 5 },
        { 5506, 2136, 15 },
        { 6127, 3772, 25 },
        { 10138, 8077, 35 },
        { 10139, 8078, 45 },
        { 10140, 8079, 55 },
    };

    // Warlock Create Healthstone ranks 1-5. traderLevel is the base item's
    // required_level; the Improved Healthstone variants share it.
    struct ConjuredStoneRow
    {
        uint32_t spellId = 0;
        uint32_t baseItem = 0;
        uint32_t improved1Item = 0;
        uint32_t improved2Item = 0;
        uint32_t traderLevel = 0;
    };

    inline constexpr ConjuredStoneRow kHealthstoneRanks[] =
    {
        { 6201, 5512, 19004, 19005, 1 },
        { 6202, 5511, 19006, 19007, 12 },
        { 5699, 5509, 19008, 19009, 24 },
        { 11729, 5510, 19010, 19011, 36 },
        { 11730, 9421, 19012, 19013, 48 },
    };

    inline constexpr uint32_t kConjureFoodRankCount =
        sizeof(kConjureFoodRanks) / sizeof(kConjureFoodRanks[0]);
    inline constexpr uint32_t kConjureWaterRankCount =
        sizeof(kConjureWaterRanks) / sizeof(kConjureWaterRanks[0]);
    inline constexpr uint32_t kHealthstoneRankCount =
        sizeof(kHealthstoneRanks) / sizeof(kHealthstoneRanks[0]);

    // Best rank the bot knows (HasSpell) that the trader can use
    // (row.traderLevel <= traderLevel). Rows ascend, so the last match wins.
    template <typename HasSpell>
    inline ConjuredRankRow const* PickConjuredRank(ConjuredRankRow const* rows,
        uint32_t rowCount, HasSpell hasSpell, uint32_t traderLevel)
    {
        ConjuredRankRow const* best = nullptr;
        for (uint32_t i = 0; i < rowCount; ++i)
            if (rows[i].traderLevel <= traderLevel && hasSpell(rows[i].spellId))
                best = &rows[i];
        return best;
    }

    inline uint32_t HealthstoneItem(ConjuredStoneRow const& row, bool improved1, bool improved2)
    {
        if (improved2)
            return row.improved2Item;
        if (improved1)
            return row.improved1Item;
        return row.baseItem;
    }

    // Same rule for healthstones: best known Create Healthstone rank capped by
    // trader level, with the Improved Healthstone variant when talented.
    template <typename HasSpell>
    inline uint32_t PickHealthstoneItem(HasSpell hasSpell, uint32_t traderLevel,
        bool improved1, bool improved2)
    {
        ConjuredStoneRow const* best = nullptr;
        for (uint32_t i = 0; i < kHealthstoneRankCount; ++i)
            if (kHealthstoneRanks[i].traderLevel <= traderLevel && hasSpell(kHealthstoneRanks[i].spellId))
                best = &kHealthstoneRanks[i];
        return best ? HealthstoneItem(*best, improved1, improved2) : 0;
    }

    // Trader-side healthstone check: any rank or variant counts.
    inline bool IsHealthstoneItem(uint32_t itemId)
    {
        for (ConjuredStoneRow const& row : kHealthstoneRanks)
            if (itemId == row.baseItem ||
                itemId == row.improved1Item ||
                itemId == row.improved2Item)
                return true;
        return false;
    }

    enum class ConjuredTradeService : uint8_t
    {
        None,
        Mage,
        Warlock,
    };

    struct ConjuredTradeFacts
    {
        bool settingOn = false;
        bool traderIsRealPlayer = false;
        bool botSideEmpty = true;
        bool alreadyServedThisWindow = false;
        ConjuredTradeService service = ConjuredTradeService::None;
        uint32_t traderLevel = 0;
        bool traderUsesMana = false;
        bool traderCarriesHealthstone = false;
        bool improvedHealthstone1 = false;
        bool improvedHealthstone2 = false;
    };

    struct ConjuredTradePlan
    {
        uint32_t foodItem = 0;
        uint32_t waterItem = 0;
        uint32_t healthstoneItem = 0;

        bool Any() const { return foodItem || waterItem || healthstoneItem; }
    };

    // One service per window: another bot, an occupied bot side or an
    // already-served window gets nothing, so a placed item is never
    // overwritten.
    inline bool ShouldServeConjuredTrade(ConjuredTradeFacts const& facts)
    {
        return facts.settingOn && facts.traderIsRealPlayer && facts.botSideEmpty &&
            !facts.alreadyServedThisWindow;
    }

    // The goods to put in the window, or an empty plan. A mana user gets water
    // beside the food; a trader who already carries a healthstone gets no
    // second one.
    template <typename HasSpell>
    inline ConjuredTradePlan PlanConjuredTrade(ConjuredTradeFacts const& facts, HasSpell hasSpell)
    {
        ConjuredTradePlan plan;
        if (!ShouldServeConjuredTrade(facts))
            return plan;

        if (facts.service == ConjuredTradeService::Mage)
        {
            if (ConjuredRankRow const* food = PickConjuredRank(kConjureFoodRanks,
                    kConjureFoodRankCount, hasSpell, facts.traderLevel))
                plan.foodItem = food->itemId;
            if (facts.traderUsesMana)
                if (ConjuredRankRow const* water = PickConjuredRank(kConjureWaterRanks,
                        kConjureWaterRankCount, hasSpell, facts.traderLevel))
                    plan.waterItem = water->itemId;
        }
        else if (facts.service == ConjuredTradeService::Warlock && !facts.traderCarriesHealthstone)
        {
            plan.healthstoneItem = PickHealthstoneItem(hasSpell, facts.traderLevel,
                facts.improvedHealthstone1, facts.improvedHealthstone2);
        }

        return plan;
    }
}
