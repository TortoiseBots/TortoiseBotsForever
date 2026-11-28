// The seller's listing prices on ForeverCore (TBF #304, ported from TB runtime/AhBotPricing.cpp, itself ported
// from mod-ah-bot-plus AuctionHouseBot.cpp@f6858329): every `AiPlayerbot.AhBot.*` price and stack key keeps its
// TB meaning, and the pure rules in runtime/policy/ah/AhBotPricingPolicy.h do the arithmetic.
#include "host/TbCoreGlue.h"
#include "host/TbHostAhBotPricing.h"


#include "playerbot/PlayerbotAIConfig.h"
#include "runtime/policy/ah/AhBotPricingPolicy.h"

#include <utility>

namespace tbhost
{
namespace ahbot
{

using namespace ai;   // the price-class and quality names the TB pricing rules use

namespace
{

ai::AhBotItemSpec MakeItemSpec(ItemTemplate const* proto)
{
    ai::AhBotItemSpec spec;
    spec.itemId = proto->GetId();
    spec.itemClass = proto->GetClass();
    spec.itemSubClass = proto->GetSubClass();
    spec.quality = proto->GetQuality();
    spec.itemLevel = proto->GetBaseItemLevel();
    spec.sellPrice = proto->GetSellPrice();
    spec.maxStackSize = proto->GetMaxStackSize();
    spec.bagFamily = proto->GetBagFamily();
    spec.lockId = proto->GetLockID();
    return spec;
}

uint32_t RandRange(uint32_t lo, uint32_t hi)
{
    if (lo >= hi)
        return lo;
    return urand(lo, hi);
}

} // namespace

Pricing& Pricing::Instance()
{
    static Pricing instance;
    return instance;
}

void Pricing::EnsureLoaded() const
{
    if (!m_loaded)
        const_cast<Pricing*>(this)->Reload();
}

void Pricing::Reload()
{
    ai::AhBotPricingConfig cfg = ai::MakeDefaultVanillaPricingConfig();
    PlayerbotAIConfig const& aiCfg = sPlayerbotAIConfig;

    cfg.completeItemValueOverrideEnabled = aiCfg.ahBotCompleteItemValueOverrideEnabled;
    cfg.completeItemValueOverrideItems = ai::ParseItemValuePairs(aiCfg.ahBotCompleteItemValueOverrideItems);
    cfg.completeItemValueOverrideDoApplyBidVariations = aiCfg.ahBotCompleteItemValueOverrideDoApplyBidVariations;
    cfg.completeItemValueOverrideDoApplyBuyoutVariations = aiCfg.ahBotCompleteItemValueOverrideDoApplyBuyoutVariations;

    cfg.maxBuyoutPriceInCopper = aiCfg.ahBotMaxBuyoutPriceInCopper;
    cfg.buyoutVariationReducePercent = aiCfg.ahBotBuyoutVariationReducePercent;
    cfg.buyoutVariationAddPercent = aiCfg.ahBotBuyoutVariationAddPercent;
    cfg.bidVariationHighReducePercent = aiCfg.ahBotBidVariationHighReducePercent;
    cfg.bidVariationLowReducePercent = aiCfg.ahBotBidVariationLowReducePercent;
    cfg.buyoutBelowVendorVariationAddPercentEnabled = aiCfg.ahBotBuyoutBelowVendorVariationAddPercentEnabled;
    cfg.buyoutBelowVendorVariationAddPercent = aiCfg.ahBotBuyoutBelowVendorVariationAddPercent;
    cfg.buyerAcceptablePriceModifier = aiCfg.ahBotBuyerAcceptablePriceModifier;

    cfg.useItemSellPriceIfHigherThanPriceMinimumCenterBase = aiCfg.ahBotPriceMinimumCenterBaseUseItemSellPriceIfHigher;
    cfg.priceMinimumCenterBaseOverrides = ai::ParseItemValuePairs(aiCfg.ahBotPriceMinimumCenterBaseOverrideItems);
    cfg.priceMinimumCenterBase[kAhBotPriceClassConsumable] = aiCfg.ahBotPriceMinimumCenterBaseConsumable;
    cfg.priceMinimumCenterBase[kAhBotPriceClassContainer] = aiCfg.ahBotPriceMinimumCenterBaseContainer;
    cfg.priceMinimumCenterBase[kAhBotPriceClassWeapon] = aiCfg.ahBotPriceMinimumCenterBaseWeapon;
    cfg.priceMinimumCenterBase[kAhBotPriceClassArmor] = aiCfg.ahBotPriceMinimumCenterBaseArmor;
    cfg.priceMinimumCenterBase[kAhBotPriceClassReagent] = aiCfg.ahBotPriceMinimumCenterBaseReagent;
    cfg.priceMinimumCenterBase[kAhBotPriceClassProjectile] = aiCfg.ahBotPriceMinimumCenterBaseProjectile;
    cfg.priceMinimumCenterBase[kAhBotPriceClassTradeGoods] = aiCfg.ahBotPriceMinimumCenterBaseTradeGood;
    cfg.priceMinimumCenterBase[kAhBotPriceClassGeneric] = aiCfg.ahBotPriceMinimumCenterBaseGeneric;
    cfg.priceMinimumCenterBase[kAhBotPriceClassRecipe] = aiCfg.ahBotPriceMinimumCenterBaseRecipe;
    cfg.priceMinimumCenterBase[kAhBotPriceClassQuiver] = aiCfg.ahBotPriceMinimumCenterBaseQuiver;
    cfg.priceMinimumCenterBase[kAhBotPriceClassQuest] = aiCfg.ahBotPriceMinimumCenterBaseQuest;
    cfg.priceMinimumCenterBase[kAhBotPriceClassKey] = aiCfg.ahBotPriceMinimumCenterBaseKey;
    cfg.priceMinimumCenterBase[kAhBotPriceClassMisc] = aiCfg.ahBotPriceMinimumCenterBaseMisc;

    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::ConsumablePotion)] = aiCfg.ahBotAdvancedPricingConsumablePotionEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::ConsumableElixir)] = aiCfg.ahBotAdvancedPricingConsumableElixirEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::ConsumableFlask)] = aiCfg.ahBotAdvancedPricingConsumableFlaskEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodCloth)] = aiCfg.ahBotAdvancedPricingTradeGoodClothEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodHerb)] = aiCfg.ahBotAdvancedPricingTradeGoodHerbEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodMetalStone)] = aiCfg.ahBotAdvancedPricingTradeGoodMetalStoneEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodLeather)] = aiCfg.ahBotAdvancedPricingTradeGoodLeatherEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodEnchanting)] = aiCfg.ahBotAdvancedPricingTradeGoodEnchantingEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodElemental)] = aiCfg.ahBotAdvancedPricingTradeGoodElementalEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::TradeGoodMeat)] = aiCfg.ahBotAdvancedPricingTradeGoodMeatEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::MiscJunk)] = aiCfg.ahBotAdvancedPricingMiscJunkEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::MiscMount)] = aiCfg.ahBotAdvancedPricingMiscMountEnabled;
    cfg.advancedPricingEnabled[static_cast<size_t>(ai::AhBotAdvancedGroup::MiscPet)] = aiCfg.ahBotAdvancedPricingMiscPetEnabled;

    cfg.priceMultiplierCategory[kAhBotPriceClassConsumable] = aiCfg.ahBotPriceMultiplierCategoryConsumable;
    cfg.priceMultiplierCategory[kAhBotPriceClassContainer] = aiCfg.ahBotPriceMultiplierCategoryContainer;
    cfg.priceMultiplierCategory[kAhBotPriceClassWeapon] = aiCfg.ahBotPriceMultiplierCategoryWeapon;
    cfg.priceMultiplierCategory[kAhBotPriceClassArmor] = aiCfg.ahBotPriceMultiplierCategoryArmor;
    cfg.priceMultiplierCategory[kAhBotPriceClassReagent] = aiCfg.ahBotPriceMultiplierCategoryReagent;
    cfg.priceMultiplierCategory[kAhBotPriceClassProjectile] = aiCfg.ahBotPriceMultiplierCategoryProjectile;
    cfg.priceMultiplierCategory[kAhBotPriceClassTradeGoods] = aiCfg.ahBotPriceMultiplierCategoryTradeGood;
    cfg.priceMultiplierCategory[kAhBotPriceClassGeneric] = aiCfg.ahBotPriceMultiplierCategoryGeneric;
    cfg.priceMultiplierCategory[kAhBotPriceClassRecipe] = aiCfg.ahBotPriceMultiplierCategoryRecipe;
    cfg.priceMultiplierCategory[kAhBotPriceClassQuiver] = aiCfg.ahBotPriceMultiplierCategoryQuiver;
    cfg.priceMultiplierCategory[kAhBotPriceClassQuest] = aiCfg.ahBotPriceMultiplierCategoryQuest;
    cfg.priceMultiplierCategory[kAhBotPriceClassKey] = aiCfg.ahBotPriceMultiplierCategoryKey;
    cfg.priceMultiplierCategory[kAhBotPriceClassMisc] = aiCfg.ahBotPriceMultiplierCategoryMisc;

    cfg.priceMultiplierQuality[kAhBotPriceQualityPoor] = aiCfg.ahBotPriceMultiplierQualityPoor;
    cfg.priceMultiplierQuality[kAhBotPriceQualityNormal] = aiCfg.ahBotPriceMultiplierQualityNormal;
    cfg.priceMultiplierQuality[kAhBotPriceQualityUncommon] = aiCfg.ahBotPriceMultiplierQualityUncommon;
    cfg.priceMultiplierQuality[kAhBotPriceQualityRare] = aiCfg.ahBotPriceMultiplierQualityRare;
    cfg.priceMultiplierQuality[kAhBotPriceQualityEpic] = aiCfg.ahBotPriceMultiplierQualityEpic;
    cfg.priceMultiplierQuality[kAhBotPriceQualityLegendary] = aiCfg.ahBotPriceMultiplierQualityLegendary;
    cfg.priceMultiplierQuality[kAhBotPriceQualityArtifact] = aiCfg.ahBotPriceMultiplierQualityArtifact;

    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassConsumable] = aiCfg.ahBotPriceMultiplierItemLevelCategoryConsumable;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassContainer] = aiCfg.ahBotPriceMultiplierItemLevelCategoryContainer;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassWeapon] = aiCfg.ahBotPriceMultiplierItemLevelCategoryWeapon;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassArmor] = aiCfg.ahBotPriceMultiplierItemLevelCategoryArmor;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassReagent] = aiCfg.ahBotPriceMultiplierItemLevelCategoryReagent;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassProjectile] = aiCfg.ahBotPriceMultiplierItemLevelCategoryProjectile;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassTradeGoods] = aiCfg.ahBotPriceMultiplierItemLevelCategoryTradeGood;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassGeneric] = aiCfg.ahBotPriceMultiplierItemLevelCategoryGeneric;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassRecipe] = aiCfg.ahBotPriceMultiplierItemLevelCategoryRecipe;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassQuiver] = aiCfg.ahBotPriceMultiplierItemLevelCategoryQuiver;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassQuest] = aiCfg.ahBotPriceMultiplierItemLevelCategoryQuest;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassKey] = aiCfg.ahBotPriceMultiplierItemLevelCategoryKey;
    cfg.priceMultiplierItemLevelCategory[kAhBotPriceClassMisc] = aiCfg.ahBotPriceMultiplierItemLevelCategoryMisc;

    for (uint32_t c = 0; c < ai::kAhBotPriceMaxItemClass; ++c)
        for (uint32_t q = 0; q < ai::kAhBotPriceMaxItemQuality; ++q)
            cfg.priceMultiplierCategoryQuality[c][q] = aiCfg.ahBotPriceMultiplierCategoryQuality[c][q];

    for (uint32_t q = 0; q < ai::kAhBotPriceMaxItemQuality; ++q)
    {
        cfg.priceMultiplierCategoryMountQuality[q] = aiCfg.ahBotPriceMultiplierCategoryMountQuality[q];
        cfg.priceMultiplierCategoryPetQuality[q] = aiCfg.ahBotPriceMultiplierCategoryPetQuality[q];
    }

    cfg.listingStackRandomRatio[kAhBotPriceClassConsumable] = aiCfg.ahBotListingStackRandomRatioConsumable;
    cfg.listingStackRandomRatio[kAhBotPriceClassContainer] = aiCfg.ahBotListingStackRandomRatioContainer;
    cfg.listingStackRandomRatio[kAhBotPriceClassWeapon] = aiCfg.ahBotListingStackRandomRatioWeapon;
    cfg.listingStackRandomRatio[kAhBotPriceClassArmor] = aiCfg.ahBotListingStackRandomRatioArmor;
    cfg.listingStackRandomRatio[kAhBotPriceClassReagent] = aiCfg.ahBotListingStackRandomRatioReagent;
    cfg.listingStackRandomRatio[kAhBotPriceClassProjectile] = aiCfg.ahBotListingStackRandomRatioProjectile;
    cfg.listingStackRandomRatio[kAhBotPriceClassTradeGoods] = aiCfg.ahBotListingStackRandomRatioTradeGood;
    cfg.listingStackRandomRatio[kAhBotPriceClassGeneric] = aiCfg.ahBotListingStackRandomRatioGeneric;
    cfg.listingStackRandomRatio[kAhBotPriceClassRecipe] = aiCfg.ahBotListingStackRandomRatioRecipe;
    cfg.listingStackRandomRatio[kAhBotPriceClassQuiver] = aiCfg.ahBotListingStackRandomRatioQuiver;
    cfg.listingStackRandomRatio[kAhBotPriceClassQuest] = aiCfg.ahBotListingStackRandomRatioQuest;
    cfg.listingStackRandomRatio[kAhBotPriceClassKey] = aiCfg.ahBotListingStackRandomRatioKey;
    cfg.listingStackRandomRatio[kAhBotPriceClassMisc] = aiCfg.ahBotListingStackRandomRatioMisc;

    cfg.listingStackRandomStackIncrement[kAhBotPriceClassConsumable] = aiCfg.ahBotListingStackRandomStackIncrementConsumable;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassContainer] = aiCfg.ahBotListingStackRandomStackIncrementContainer;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassWeapon] = aiCfg.ahBotListingStackRandomStackIncrementWeapon;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassArmor] = aiCfg.ahBotListingStackRandomStackIncrementArmor;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassReagent] = aiCfg.ahBotListingStackRandomStackIncrementReagent;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassProjectile] = aiCfg.ahBotListingStackRandomStackIncrementProjectile;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassTradeGoods] = aiCfg.ahBotListingStackRandomStackIncrementTradeGood;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassGeneric] = aiCfg.ahBotListingStackRandomStackIncrementGeneric;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassRecipe] = aiCfg.ahBotListingStackRandomStackIncrementRecipe;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassQuiver] = aiCfg.ahBotListingStackRandomStackIncrementQuiver;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassQuest] = aiCfg.ahBotListingStackRandomStackIncrementQuest;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassKey] = aiCfg.ahBotListingStackRandomStackIncrementKey;
    cfg.listingStackRandomStackIncrement[kAhBotPriceClassMisc] = aiCfg.ahBotListingStackRandomStackIncrementMisc;

    cfg.listingStackMaxStackSize[kAhBotPriceClassConsumable] = aiCfg.ahBotListingStackMaxStackSizeConsumable;
    cfg.listingStackMaxStackSize[kAhBotPriceClassContainer] = aiCfg.ahBotListingStackMaxStackSizeContainer;
    cfg.listingStackMaxStackSize[kAhBotPriceClassWeapon] = aiCfg.ahBotListingStackMaxStackSizeWeapon;
    cfg.listingStackMaxStackSize[kAhBotPriceClassArmor] = aiCfg.ahBotListingStackMaxStackSizeArmor;
    cfg.listingStackMaxStackSize[kAhBotPriceClassReagent] = aiCfg.ahBotListingStackMaxStackSizeReagent;
    cfg.listingStackMaxStackSize[kAhBotPriceClassProjectile] = aiCfg.ahBotListingStackMaxStackSizeProjectile;
    cfg.listingStackMaxStackSize[kAhBotPriceClassTradeGoods] = aiCfg.ahBotListingStackMaxStackSizeTradeGood;
    cfg.listingStackMaxStackSize[kAhBotPriceClassGeneric] = aiCfg.ahBotListingStackMaxStackSizeGeneric;
    cfg.listingStackMaxStackSize[kAhBotPriceClassRecipe] = aiCfg.ahBotListingStackMaxStackSizeRecipe;
    cfg.listingStackMaxStackSize[kAhBotPriceClassQuiver] = aiCfg.ahBotListingStackMaxStackSizeQuiver;
    cfg.listingStackMaxStackSize[kAhBotPriceClassQuest] = aiCfg.ahBotListingStackMaxStackSizeQuest;
    cfg.listingStackMaxStackSize[kAhBotPriceClassKey] = aiCfg.ahBotListingStackMaxStackSizeKey;
    cfg.listingStackMaxStackSize[kAhBotPriceClassMisc] = aiCfg.ahBotListingStackMaxStackSizeMisc;

    m_config = std::move(cfg);
    m_loaded = true;
}

uint32_t Pricing::StackSizeFor(ItemTemplate const* proto) const
{
    if (!proto)
        return 1;
    EnsureLoaded();
    return ai::GetStackSizeForItem(MakeItemSpec(proto), m_config, RandRange);
}

ListingPrice Pricing::PriceFor(ItemTemplate const* proto, uint32_t count) const
{
    if (!proto)
        return {};
    EnsureLoaded();
    ai::AhBotPricePair pair = ai::CalculateListingPrice(MakeItemSpec(proto), count, m_config, RandRange);
    return { pair.bid, pair.buyout };
}

uint64_t Pricing::BuyerFairValuePerUnit(ItemTemplate const* proto) const
{
    if (!proto)
        return 0;
    EnsureLoaded();
    return ai::CalculateBuyerFairValuePerUnit(MakeItemSpec(proto), m_config, RandRange);
}

} // namespace ahbot
} // namespace tbhost
