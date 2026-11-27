#include "host/TbAutoProfs.h"

#include "host/TbAutoProfsPure.h"
#include "TbBotMgr.h"

#include "Config.h"
#include "DB2Stores.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Trainer.h"

#include <array>
#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace TortoiseBots
{
namespace autoprofs
{
namespace
{

std::atomic<bool> g_enabled{ true };

constexpr std::array<uint32_t, 9> kPrimarySkills = {
    prof::SkillBlacksmithing,
    prof::SkillLeatherworking,
    prof::SkillAlchemy,
    prof::SkillHerbalism,
    prof::SkillMining,
    prof::SkillTailoring,
    prof::SkillEngineering,
    prof::SkillEnchanting,
    prof::SkillSkinning,
};

constexpr std::array<uint32_t, 11> kSupportedSkills = {
    prof::SkillBlacksmithing,
    prof::SkillLeatherworking,
    prof::SkillAlchemy,
    prof::SkillHerbalism,
    prof::SkillMining,
    prof::SkillTailoring,
    prof::SkillEngineering,
    prof::SkillEnchanting,
    prof::SkillSkinning,
    prof::SkillFirstAid,
    prof::SkillCooking,
};

struct CachedTrainerRecipe
{
    uint32_t spellId = 0;
    uint32_t reqSkillRank = 0;
    uint32_t reqLevel = 0;
    std::array<uint32_t, 3> reqAbility = { 0, 0, 0 };
};

bool HasAnyPrimaryProfession(Player const* bot)
{
    for (uint32_t skillId : kPrimarySkills)
    {
        if (bot->HasSkill(skillId))
            return true;
    }
    return false;
}

bool LearnSpellIfValid(Player* bot, uint32_t spellId)
{
    if (!bot || !spellId || bot->HasSpell(spellId))
        return false;

    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!info || !bot->IsSpellFitByClassAndRace(spellId) || !SpellMgr::IsSpellValid(info, bot, false))
        return false;

    bot->LearnSpell(spellId, false);
    return bot->HasSpell(spellId);
}

bool LearnApprenticeSkill(Player* bot, uint32_t skillId, char const* why)
{
    if (!bot || bot->HasSkill(skillId))
        return false;
    if (prof::IsPrimaryProfession(skillId) && bot->GetFreePrimaryProfessionPoints() == 0)
        return false;

    uint32_t const spellId = ApprenticeSpellForSkill(skillId);
    if (!spellId)
        return false;

    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!info || !SpellMgr::IsSpellValid(info, bot, false))
        return false;

    if (!bot->HasSpell(spellId))
        bot->LearnSpell(spellId, false);

    if (!bot->HasSkill(skillId))
        return false;

    TC_LOG_INFO("tortoisebots", "auto-profs: {} learned {} (skill {}, spell {}, val {}/{}) on {}",
        bot->GetName(), prof::SkillNameFromId(skillId), skillId, spellId,
        bot->GetSkillValue(skillId), bot->GetMaxSkillValue(skillId), why ? why : "sync");
    return true;
}

// One-time cache of Classic tradeskill trainer recipes keyed by top-level classic skill ID.
// Filters out rank-granting spells (handled explicitly by RankSpellsForSkill) and post-Classic
// expansion child lines so bots never pick up Outland/Northrend/retail recipes.
std::unordered_map<uint32_t, std::vector<CachedTrainerRecipe>> const& TrainerRecipesBySkill()
{
    static std::unordered_map<uint32_t, std::vector<CachedTrainerRecipe>> const index = []
    {
        std::unordered_map<uint32_t, std::unordered_set<uint32_t>> classicAbilitySpells;
        std::unordered_set<uint32_t> expansionAbilitySpells;
        for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
        {
            if (!ability || !ability->Spell || !ability->SkillLine)
                continue;
            SkillLineEntry const* line = sSkillLineStore.LookupEntry(ability->SkillLine);
            if (!line)
                continue;
            uint32_t const classicSkill = Player::GetClassicProfessionSkill(ability->SkillLine);
            if (!prof::IsSupportedProfession(classicSkill))
                continue;
            if (IsClassicSkillLineTier(line->ParentSkillLineID, line->ParentTierIndex))
                classicAbilitySpells[classicSkill].insert(uint32_t(ability->Spell));
            else
                expansionAbilitySpells.insert(uint32_t(ability->Spell));
        }

        std::unordered_map<uint32_t, std::unordered_map<uint32_t, CachedTrainerRecipe>> dedup;
        for (auto const& [trainerId, trainer] : sObjectMgr->GetTrainers())
        {
            if (trainer.GetType() != Trainer::Type::Tradeskill)
                continue;
            for (Trainer::Spell const& tSpell : trainer.GetSpells())
            {
                if (!tSpell.SpellId || !tSpell.ReqSkillLine)
                    continue;
                if (tSpell.ReqSkillRank > kMaxClassicSkill || tSpell.ReqLevel > kMaxClassicLevel)
                    continue;
                if (tSpell.TeachesPetAbility())
                    continue;

                SkillLineEntry const* reqLine = sSkillLineStore.LookupEntry(tSpell.ReqSkillLine);
                if (!reqLine || !IsClassicSkillLineTier(reqLine->ParentSkillLineID, reqLine->ParentTierIndex))
                    continue;

                uint32_t const classicSkill = Player::GetClassicProfessionSkill(tSpell.ReqSkillLine);
                if (!prof::IsSupportedProfession(classicSkill))
                    continue;

                SpellInfo const* trainerInfo = sSpellMgr->GetSpellInfo(tSpell.SpellId, DIFFICULTY_NONE);
                if (!trainerInfo)
                    continue;

                bool skipSpell = false;
                std::vector<uint32_t> taughtSpells;
                for (SpellEffectInfo const& eff : trainerInfo->GetEffects())
                {
                    if (eff.Effect == SPELL_EFFECT_SKILL ||
                        eff.Effect == SPELL_EFFECT_SKILL_STEP ||
                        eff.Effect == SPELL_EFFECT_LEARN_PET_SPELL)
                    {
                        skipSpell = true;
                        break;
                    }
                    if (eff.Effect == SPELL_EFFECT_LEARN_SPELL && eff.TriggerSpell > 0)
                        taughtSpells.push_back(eff.TriggerSpell);
                }
                if (skipSpell)
                    continue;
                if (taughtSpells.empty())
                    taughtSpells.push_back(tSpell.SpellId);

                auto const& classicSet = classicAbilitySpells[classicSkill];
                for (uint32_t taughtId : taughtSpells)
                {
                    if (expansionAbilitySpells.count(taughtId) && !classicSet.count(taughtId))
                        continue;

                    auto& skillMap = dedup[classicSkill];
                    auto it = skillMap.find(taughtId);
                    if (it == skillMap.end() ||
                        tSpell.ReqSkillRank < it->second.reqSkillRank ||
                        (tSpell.ReqSkillRank == it->second.reqSkillRank && tSpell.ReqLevel < it->second.reqLevel))
                    {
                        CachedTrainerRecipe rec;
                        rec.spellId = taughtId;
                        rec.reqSkillRank = tSpell.ReqSkillRank;
                        rec.reqLevel = tSpell.ReqLevel;
                        rec.reqAbility = tSpell.ReqAbility;
                        skillMap[taughtId] = rec;
                    }
                }
            }
        }

        std::unordered_map<uint32_t, std::vector<CachedTrainerRecipe>> out;
        for (auto& [skillId, skillMap] : dedup)
        {
            auto& vec = out[skillId];
            vec.reserve(skillMap.size());
            for (auto const& [spellId, rec] : skillMap)
                vec.push_back(rec);
        }
        return out;
    }();
    return index;
}

bool GrowSkillToLevel(Player* bot, uint32_t skillId, char const* why)
{
    if (!bot || !bot->HasSkill(skillId))
        return false;

    SkillGrowthInputs in;
    in.level = bot->GetLevel();
    in.guidCounter = bot->GetGUID().GetCounter();
    in.skillId = skillId;
    in.currentValue = bot->GetPureSkillValue(skillId);
    in.currentMax = bot->GetPureMaxSkillValue(skillId);
    in.currentStep = bot->GetSkillStep(skillId);

    SkillGrowthPlan const growth = PlanSkillGrowth(in);

    // Ensure rank spells up to the target step are learned before SetSkill writes the final value
    // so rank spells' SPELL_EFFECT_SKILL never reset the raised skill value.
    auto const rankSpells = RankSpellsForSkill(skillId);
    for (uint16_t step = 1; step <= growth.newStep && step <= rankSpells.size(); ++step)
    {
        uint32_t const rankSpellId = rankSpells[step - 1];
        if (!rankSpellId || bot->HasSpell(rankSpellId))
            continue;
        SpellInfo const* info = sSpellMgr->GetSpellInfo(rankSpellId, DIFFICULTY_NONE);
        if (info && SpellMgr::IsSpellValid(info, bot, false))
            bot->LearnSpell(rankSpellId, false);
    }

    if (!growth.needsUpdate)
        return false;

    bot->SetSkill(skillId, growth.newStep, growth.newValue, growth.newMax);
    TC_LOG_INFO("tortoisebots", "auto-profs: {} raised {} (skill {}, lvl {}) from {}/{} to {}/{} (step {}) on {}",
        bot->GetName(), prof::SkillNameFromId(skillId), skillId, uint32_t(bot->GetLevel()),
        in.currentValue, in.currentMax, growth.newValue, growth.newMax, growth.newStep, why ? why : "sync");
    return true;
}

uint32_t TeachRecipesForSkill(Player* bot, uint32_t skillId)
{
    if (!bot || !bot->HasSkill(skillId))
        return 0;

    auto const& bySkill = TrainerRecipesBySkill();
    auto const found = bySkill.find(skillId);
    if (found == bySkill.end())
        return 0;

    uint32_t const botSkill = bot->GetBaseSkillValue(skillId);
    uint32_t const botLevel = bot->GetLevel();
    uint32_t learned = 0;

    for (CachedTrainerRecipe const& rec : found->second)
    {
        if (bot->HasSpell(rec.spellId))
            continue;
        if (!CanAutoLearnRecipe(botSkill, botLevel, rec.reqSkillRank, rec.reqLevel))
            continue;
        bool missingReq = false;
        for (uint32_t req : rec.reqAbility)
        {
            if (req && !bot->HasSpell(req))
            {
                missingReq = true;
                break;
            }
        }
        if (missingReq)
            continue;
        if (LearnSpellIfValid(bot, rec.spellId))
            ++learned;
    }
    return learned;
}

} // namespace

void LoadConfig()
{
    g_enabled = sConfigMgr->GetBoolDefault("TortoiseBots.AutoProfessions", true);
}

bool Enabled()
{
    return g_enabled;
}

uint32_t Sync(Player* bot, char const* why)
{
    if (!Enabled() || !BotMgr::Instance().Enabled() || !bot || !bot->IsInWorld())
        return 0;
    if (!BotMgr::Instance().IsPoolBot(bot->GetGUID()))
        return 0;
    if (bot->GetLevel() < PRIMARY_PROFESSION_MIN_LEVEL)
        return 0;

    AutoProfInputs inputs;
    inputs.level = bot->GetLevel();
    inputs.classId = bot->GetClass();
    inputs.guidCounter = bot->GetGUID().GetCounter();
    inputs.isPoolBot = true;
    inputs.hasPrimaryProfession = HasAnyPrimaryProfession(bot);
    inputs.hasFirstAid = bot->HasSkill(prof::SkillFirstAid);
    inputs.hasCooking = bot->HasSkill(prof::SkillCooking);

    AutoProfPlan const plan = PlanAutoProfessions(inputs);
    uint32_t taught = 0;
    for (uint32_t skillId : plan.skillsToLearn)
    {
        if (LearnApprenticeSkill(bot, skillId, why))
            ++taught;
    }

    uint32_t recipesLearned = 0;
    for (uint32_t skillId : kSupportedSkills)
    {
        if (!bot->HasSkill(skillId))
            continue;
        if (GrowSkillToLevel(bot, skillId, why))
            ++taught;
        recipesLearned += TeachRecipesForSkill(bot, skillId);
    }

    if (recipesLearned > 0)
    {
        TC_LOG_INFO("tortoisebots", "auto-profs: {} learned {} recipe(s) at level {} on {}",
            bot->GetName(), recipesLearned, uint32_t(bot->GetLevel()), why ? why : "sync");
    }
    return taught + recipesLearned;
}

} // namespace autoprofs
} // namespace TortoiseBots
