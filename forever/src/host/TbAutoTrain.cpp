// Automatic class-spell training: caches per-class trainer ids and class skill-line spells once,
// then teaches a bot its class spells free on login, level-up, or `.tb train <bot>`.
#include "host/TbAutoTrain.h"

#include "host/TbAutoTrainPure.h"
#include "host/TbSpellChains.h"
#include "TbBotMgr.h"

#include "Config.h"
#include "DB2Stores.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
class PlayerbotAI;
#include "playerbot/PlayerbotAIConfig.h"
#endif

#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_set>
#include <vector>

namespace tbhost
{
namespace autotrain
{
namespace
{

struct Index
{
    std::array<std::vector<uint32_t>, MAX_CLASSES> trainersByClass;
    std::array<std::vector<uint32_t>, MAX_CLASSES> lineSpellsByClass;
};

std::mutex g_indexMutex;
std::shared_ptr<Index const> g_index;
std::atomic<bool> g_enabled{ true };

std::shared_ptr<Index const> CurrentIndex()
{
    std::lock_guard<std::mutex> lock(g_indexMutex);
    return g_index;
}

std::shared_ptr<Index const> EnsureIndex()
{
    std::shared_ptr<Index const> index = CurrentIndex();
    if (!index)
    {
        BuildIndex();
        index = CurrentIndex();
    }
    return index;
}

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
bool IsPoolBot(Player* bot)
{
    return bot && TortoiseBots::BotMgr::Instance().IsPoolBot(bot->GetGUID());
}

bool KnowsAnyBookSpell(Player* bot, uint8_t classId, uint8_t level)
{
    for (BookSpell const& row : kBookSpells)
        if (row.playerClass == classId && row.level <= level && bot->HasSpell(row.spellId))
            return true;
    return false;
}

// The first book sync of a bot this server run seeds the list even with the restore setting off; a later login
// (after a respec) does not. A restart forgets the mark, which is the one gap the setting itself cannot close.
bool BookSyncSeenBefore(Player* bot)
{
    static std::mutex mutex;
    static std::set<uint64_t> seen;
    std::lock_guard<std::mutex> lock(mutex);
    return !seen.insert(bot->GetGUID().GetCounter()).second;
}

// One line per missing id per server run, not one per login of every pool bot.
void LogUnknownSpellOnce(uint32_t spellId, char const* listName)
{
    static std::mutex mutex;
    static std::set<uint32_t> logged;
    std::lock_guard<std::mutex> lock(mutex);
    if (!logged.insert(spellId).second)
        return;
    TC_LOG_INFO("tortoisebots", "autotrain: spell id {} from the {} list is not in the core's spell store; skipped", spellId, listName);
}

uint32_t LearnBookSpells(Player* bot)
{
    uint32_t taught = 0;
    for (BookSpell const& row : kBookSpells)
    {
        if (row.playerClass != bot->GetClass())
            continue;
        if (!ShouldLearnBookSpell(row.level, bot->GetLevel(), bot->HasSpell(row.spellId)))
            continue;
        if (!sSpellMgr->GetSpellInfo(row.spellId, DIFFICULTY_NONE))
        {
            LogUnknownSpellOnce(row.spellId, "class book");
            continue;
        }
        bot->LearnSpell(row.spellId, false);
        if (bot->HasSpell(row.spellId))
            ++taught;
    }
    return taught;
}

uint32_t LearnExtraSpells(Player* bot)
{
    uint32_t taught = 0;
    for (uint32_t spellId : sPlayerbotAIConfig.randomBotSpellIds)
    {
        if (spellId == 0 || bot->HasSpell(spellId))
            continue;
        bool const exists = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE) != nullptr;
        if (!ShouldLearnExtraSpell(IsPoolBot(bot), exists, false))
        {
            if (!exists)
                LogUnknownSpellOnce(spellId, "admin extra-spell");
            continue;
        }
        bot->LearnSpell(spellId, false);
        if (bot->HasSpell(spellId))
            ++taught;
    }
    return taught;
}
#endif

} // namespace

void LoadConfig()
{
    g_enabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.AutoLearnOnLevel", true), std::memory_order_release);
}

bool Enabled()
{
    return g_enabled.load(std::memory_order_acquire);
}

void BuildIndex()
{
    auto index = std::make_shared<Index>();
    for (auto const& [id, trainer] : sObjectMgr->GetTrainers())
    {
        if (trainer.GetType() != Trainer::Type::None)
            continue;
        uint32_t const mask = trainer.GetClassMask();
        // Only trainers dedicated to a single class (multi-class masks hold riding/recipe trainers).
        if (mask == 0 || (mask & (mask - 1)) != 0)
            continue;
        for (uint8_t cls = CLASS_WARRIOR; cls < MAX_CLASSES; ++cls)
        {
            if (mask == (1u << (cls - 1)))
            {
                index->trainersByClass[cls].push_back(id);
                break;
            }
        }
    }
    for (uint8_t cls = CLASS_WARRIOR; cls < MAX_CLASSES; ++cls)
    {
        std::set<uint32> const lineSpells = TortoiseBots::spells::ClassLineSpells(cls);
        index->lineSpellsByClass[cls].assign(lineSpells.begin(), lineSpells.end());
    }
    std::lock_guard<std::mutex> lock(g_indexMutex);
    g_index = std::move(index);
}

uint32_t TeachClassSpells(Player* bot, Tally& out, SpellEvent event)
{
    out = Tally{};
    if (!bot)
        return 0;
    uint8_t const classId = bot->GetClass();
    if (classId == 0 || classId >= MAX_CLASSES)
        return 0;

    std::shared_ptr<Index const> const index = EnsureIndex();
    std::vector<uint32_t> const& classTrainers = index->trainersByClass[classId];
    std::vector<uint32_t> const& lineSpells = index->lineSpellsByClass[classId];
    ChrClassesEntry const* classEntry = sChrClassesStore.LookupEntry(classId);

    std::unordered_set<uint32_t> knownBefore;
    knownBefore.reserve(bot->GetSpellMap().size());
    for (auto const& [spellId, spell] : bot->GetSpellMap())
        knownBefore.insert(spellId);

    uint32_t pass = 0;
    for (; pass < 8; ++pass)
    {
        uint32_t passTaught = 0;
        out.trainers = 0;
        for (uint32_t trainerId : classTrainers)
        {
            Trainer::Trainer const* trainer = sObjectMgr->GetTrainer(trainerId);
            if (!trainer)
                continue;
            ++out.trainers;
            passTaught += trainer->TeachAvailableSpellsFree(bot, &out.trainerTally);
        }
        out.trainerTaught += passTaught;

        uint32_t lineThisPass = 0;
        if (classEntry)
        {
            for (uint32_t spellId : lineSpells)
            {
                SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
                if (!info)
                    continue;
                bool const alreadyKnown = bot->HasSpell(spellId);
                uint32_t const rank = TortoiseBots::spells::RankOf(spellId);
                if (!alreadyKnown && info->SpellLevel != 0 && info->SpellLevel <= bot->GetLevel()
                    && info->SpellFamilyName == classEntry->SpellClassSet
                    && ShouldSkipRetailChainless(spellId, rank))
                {
                    ++out.retailSkipped;
                    continue;
                }
                if (!ShouldTeachClassLineSpell(uint8_t(info->SpellLevel), bot->GetLevel(),
                        info->SpellFamilyName, classEntry->SpellClassSet, alreadyKnown, spellId, rank))
                    continue;
                if (!bot->IsSpellFitByClassAndRace(info->Id) || !SpellMgr::IsSpellValid(info, bot, false))
                    continue;
                bot->LearnSpell(info->Id, false);
                ++lineThisPass;
            }
        }
        out.lineTaught += lineThisPass;
        if (!passTaught && !lineThisPass)
        {
            ++pass;
            break;
        }
    }
    out.passes = pass;

    // A retail-era spell of a trainer row that is in no verified chain is not taught: take newly added ones back.
    std::vector<uint32_t> taken;
    for (auto const& [spellId, spell] : bot->GetSpellMap())
    {
        if (ShouldRemovePostTrain(spellId, TortoiseBots::spells::RankOf(spellId), knownBefore.count(spellId) != 0))
            taken.push_back(spellId);
    }
    for (uint32_t spellId : taken)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        out.removed += std::to_string(spellId) + ":" + (info && info->SpellName ? info->SpellName->Str[LOCALE_enUS] : "?") + " ";
        bot->RemoveSpell(spellId, false, false);
        ++out.removedCount;
    }
    out.trainerTaught = NetTrainerTaught(out.trainerTaught, out.removedCount);

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    // Hires and the player's alts keep their current rules: the book list and the admin list are pool-only.
    if (IsPoolBot(bot))
    {
        if (ShouldRestoreDroppedSpells(sPlayerbotAIConfig.autoLearnDroppedSpells, event,
                KnowsAnyBookSpell(bot, classId, bot->GetLevel()) || BookSyncSeenBefore(bot)))
            out.bookTaught = LearnBookSpells(bot);
        out.extraTaught = LearnExtraSpells(bot);
    }
#else
    (void)event;
#endif
    return out.TotalTaught();
}

uint32_t Sync(Player* bot, char const* why)
{
    bool const isBot = bot && TortoiseBots::BotMgr::Instance().IsBot(bot->GetGUID());
    if (!ShouldAutoTrainOnEvent(Enabled(), isBot))
        return 0;

    Tally tally;
    SpellEvent const event = (why && std::strcmp(why, "level") == 0) ? SpellEvent::LevelUp : SpellEvent::Login;
    uint32_t const taught = TeachClassSpells(bot, tally, event);
    if (taught > 0)
    {
        TC_LOG_INFO("tortoisebots", "autotrain: {} learned {} spell(s) ({} trainer, {} line, {} book, {} extra) at level {} on {}",
            bot->GetName(), taught, tally.trainerTaught, tally.lineTaught, tally.bookTaught, tally.extraTaught,
            uint32_t(bot->GetLevel()), why ? why : "sync");
    }
    return taught;
}

} // namespace autotrain
} // namespace tbhost
