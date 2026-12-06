// Host half of bot talent spending: maps Forever Talent.db2 IDs to TraitNode/TraitNodeEntry
// via TraitDefinition SpellID, validates each step with TraitMgr::ValidateConfigForCommit,
// and commits via Player::UpdateTraitConfig so the 1.60 client tab and #122 spec choice stay in sync.
#include "host/TbTalents.h"

#include "host/TbAutogear.h"
#include "host/TbTalentsPure.h"
#include "slice/SliceSpecPolicy.h"
#include "TbBotMgr.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "DB2Stores.h"
#include "DBCEnums.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "TraitMgr.h"
#include "TraitPacketsCommon.h"

#include "SpellInfo.h"
#include "SpellMgr.h"
#include "host/TbSpellHelpers.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "PlayerbotAIStorage.h"
#endif

namespace TortoiseBots
{
namespace talents
{
namespace
{

std::atomic<bool> g_enabled{ true };
std::atomic<bool> g_censusSpec{ true };

struct ResolvedNode
{
    int32 traitNodeId = 0;
    int32 traitNodeEntryId = 0;
    int32 maxRanks = 0;
};

struct ClassTalentCache
{
    std::unordered_map<int32, int> nodeTab; // TraitNodeID -> 0..2
    std::unordered_map<uint32, ResolvedNode> talentToNode; // Talent.db2 ID -> TraitNode/Entry
    std::unordered_map<int32, uint32> nodeToTalent; // TraitNodeID -> Talent.db2 ID
    std::unordered_map<uint32, ResolvedNode> nodeById; // TraitNodeID -> node, for build steps that name a node
    std::unordered_map<int32, uint32> nodeSpell; // TraitNodeID -> the node entry's rank-1 spell, for a talent Talent.db2 has no row for
    std::vector<FallbackNode> fallbackNodes;
};

ClassTalentCache const& CacheForClass(uint8 classId)
{
    static std::mutex mutex;
    static std::map<uint8, ClassTalentCache> cache;

    std::lock_guard<std::mutex> lock(mutex);
    auto it = cache.find(classId);
    if (it != cache.end())
        return it->second;

    ClassTalentCache built;
    if (ChrSpecializationEntry const* spec = sDB2Manager.GetChrSpecializationByIndex(classId, 0))
    {
        WorldPackets::Traits::TraitConfig dummy;
        dummy.Type = TraitConfigType::Combat;
        dummy.ChrSpecializationID = spec->ID;

        std::vector<TraitMgr::NodeEntryInfo> const entries = TraitMgr::GetNodeEntriesForConfig(dummy);
        std::vector<TortoiseBots::slice::spec::TraitNodeLayout> layout;
        layout.reserve(entries.size());

        std::unordered_map<int32, ResolvedNode> spellToNode;
        for (TraitMgr::NodeEntryInfo const& e : entries)
        {
            if (TraitNodeEntry const* node = sTraitNodeStore.LookupEntry(e.TraitNodeID))
                layout.push_back({ e.TraitNodeID, node->PosX, node->PosY });

            if (TraitDefinitionEntry const* def = sTraitDefinitionStore.LookupEntry(e.TraitDefinitionID))
            {
                ResolvedNode rn{ e.TraitNodeID, e.TraitNodeEntryID, e.MaxRanks };
                if (def->SpellID)
                {
                    spellToNode.emplace(def->SpellID, rn);
                    if (built.nodeSpell.find(e.TraitNodeID) == built.nodeSpell.end())
                        built.nodeSpell.emplace(e.TraitNodeID, uint32(def->SpellID));
                }
                if (def->VisibleSpellID)
                    spellToNode.emplace(def->VisibleSpellID, rn);
                if (def->OverridesSpellID)
                    spellToNode.emplace(def->OverridesSpellID, rn);
            }
        }

        built.nodeTab = TortoiseBots::slice::spec::BuildNodeTabMap(layout);

        for (TraitMgr::NodeEntryInfo const& e : entries)
            built.nodeById.emplace(uint32(e.TraitNodeID), ResolvedNode{ e.TraitNodeID, e.TraitNodeEntryID, e.MaxRanks });

        std::unordered_set<int32> seenFallback;
        for (TraitMgr::NodeEntryInfo const& e : entries)
        {
            if (!seenFallback.insert(e.TraitNodeID).second)
                continue;
            auto tit = built.nodeTab.find(e.TraitNodeID);
            if (tit == built.nodeTab.end())
                continue;
            if (TraitNodeEntry const* node = sTraitNodeStore.LookupEntry(e.TraitNodeID))
                built.fallbackNodes.push_back({ e.TraitNodeID, e.TraitNodeEntryID, e.MaxRanks, node->PosX, node->PosY, tit->second });
        }

        for (TalentEntry const* tal : sTalentStore)
        {
            if (!tal || !TalentMatchesClass(tal->ClassID, classId))
                continue;
            ResolvedNode found;
            bool ok = false;
            if (tal->SpellID)
            {
                auto sit = spellToNode.find(int32(tal->SpellID));
                if (sit != spellToNode.end())
                {
                    found = sit->second;
                    ok = true;
                }
            }
            if (!ok)
            {
                for (uint32 rankSpell : tal->SpellRank)
                {
                    if (!rankSpell)
                        continue;
                    auto sit = spellToNode.find(int32(rankSpell));
                    if (sit != spellToNode.end())
                    {
                        found = sit->second;
                        ok = true;
                        break;
                    }
                }
            }
            if (ok)
            {
                built.talentToNode[tal->ID] = found;
                built.nodeToTalent.emplace(found.traitNodeId, tal->ID);
            }
        }
    }

    return cache.emplace(classId, std::move(built)).first->second;
}

ResolvedNode const* FindStepNode(ClassTalentCache const& cache, uint32 stepId)
{
    auto tit = cache.talentToNode.find(stepId);
    if (tit != cache.talentToNode.end())
        return &tit->second;
    if (IsTraitNodeStepId(stepId))
    {
        auto nit = cache.nodeById.find(stepId);
        if (nit != cache.nodeById.end())
            return &nit->second;
    }
    return nullptr;
}

std::mutex g_roleTreeMutex;
std::unordered_map<uint64_t, int8> g_roleTrees;

int8 ForcedSpecTab(ObjectGuid guid)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    return PlayerbotAIStorage::Instance().GetPlayerForcedSpecTab(guid);
#else
    (void)guid;
    return -1;
#endif
}

// The bot's own role (a hire's, `.bot role`/`.tb role`), never one a run, the dungeon finder or a group fill holds for a while:
// a level-up during a run must not spend on the run's role. 1 = tank, 2 = healer (PlayerbotAI::SetForcedRole), 0 = none.
uint8 LastingRole(ObjectGuid guid)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    return PlayerbotAIStorage::Instance().GetPlayerLastingRole(guid);
#else
    (void)guid;
    return 0;
#endif
}

TalentsReport ApplyTalents(Player* bot, char const* why, bool ignoreConfigFlag, bool reset)
{
    TalentsReport report;
    if (!bot || !BotMgr::Instance().IsBot(bot->GetGUID()))
        return report;
    if (!ignoreConfigFlag && !Enabled())
        return report;
    if (bot->GetLevel() < 10)
        return report;

    int32 const activeConfigId = *bot->m_activePlayerData->ActiveCombatTraitConfigID;
    UF::TraitConfig const* currentConfig = activeConfigId ? bot->GetTraitConfig(activeConfigId) : nullptr;
    if (!currentConfig)
        return report;

    ClassTalentCache const& cache = CacheForClass(bot->GetClass());
    WorldPackets::Traits::TraitConfig working(*currentConfig);

    auto countTabs = [&](WorldPackets::Traits::TraitConfig const& cfg)
    {
        report.tabCounts[0] = report.tabCounts[1] = report.tabCounts[2] = 0;
        report.spent = 0;
        for (WorldPackets::Traits::TraitEntry const& e : cfg.Entries)
        {
            if (e.Rank <= 0)
                continue;
            report.spent += e.Rank;
            auto tit = cache.nodeTab.find(e.TraitNodeID);
            if (tit != cache.nodeTab.end() && tit->second >= 0 && tit->second < 3)
                report.tabCounts[tit->second] += e.Rank;
        }
    };

    int32 const expectedTotal = bot->GetLevel() >= 10 ? int32(bot->GetLevel()) - 9 : 0;
    int8 const forced = ForcedSpecTab(bot->GetGUID());
    int const roleTree = RoleTree(bot->GetGUID().GetCounter());
    bool const censusSpec = g_censusSpec.load(std::memory_order_relaxed) && BotMgr::Instance().IsPoolBot(bot->GetGUID());

    uint8 const lastingRole = LastingRole(bot->GetGUID());

    // A respec re-spends the spec the bot already plays: the tab is picked from the points as they stand, before the
    // spent entries go, so a bot without a forced tab does not roll into another tree. The bot's own role's tree (a druid tank's
    // Feral) comes before the roll for a bot with no points, and before the old points for a respec.
    countTabs(working);
    report.tab = PickSpecTabForBot(
        bot->GetClass(),
        bot->GetGUID().GetCounter(),
        SpendForcedTab(forced, roleTree, report.tabCounts[0], report.tabCounts[1], report.tabCounts[2]),
        report.tabCounts[0],
        report.tabCounts[1],
        report.tabCounts[2],
        censusSpec,
        RoleTreeTab(bot->GetClass(), lastingRole),
        reset);

    // The ranks as the bot holds them (a rank keyed by its Talent.db2 id and its node id): before a respec they pick its build
    // when it has no own role (PickBuildVariantForRespec), after it they are what the plan builds on.
    auto readRanks = [&](WorldPackets::Traits::TraitConfig const& cfg)
    {
        std::unordered_map<uint32, uint8> ranks;
        for (WorldPackets::Traits::TraitEntry const& e : cfg.Entries)
        {
            if (e.Rank <= 0)
                continue;
            uint8 const rank = uint8(std::min<int32>(255, e.Rank));
            auto nit = cache.nodeToTalent.find(e.TraitNodeID);
            if (nit != cache.nodeToTalent.end())
                ranks[nit->second] = rank;
            ranks[uint32(e.TraitNodeID)] = rank;
        }
        return ranks;
    };
    std::unordered_map<uint32, uint8> const ranksBeforeReset = readRanks(working);

    // A respec removes the points the player spent, never the granted ranks a class entry carries on its own.
    if (reset)
    {
        std::erase_if(working.Entries, [](WorldPackets::Traits::TraitEntry const& entry)
        {
            return !RespecKeepsEntry(entry.GrantedRanks);
        });
        for (WorldPackets::Traits::TraitEntry& entry : working.Entries)
            entry.Rank = 0;
    }

    countTabs(working);
    report.free = std::max<int32>(0, expectedTotal - report.spent);

    std::unordered_map<uint32, uint8> const currentRanks = reset ? readRanks(working) : ranksBeforeReset;

    // A feral druid tank spends on the bear build (Thick Hide), not the cat's: the points already spent pick the build, the bot's
    // lasting role only when they do not tell (TbTalentsPure.h PickBuildVariant), so the two builds never mix. A respec takes the
    // bot's own role, or without one the build its old points were (PickBuildVariantForRespec).
    report.variant = reset
        ? PickBuildVariantForRespec(bot->GetClass(), report.tab, lastingRole, ranksBeforeReset)
        : PickBuildVariant(bot->GetClass(), report.tab, lastingRole == 1, currentRanks);
    // Picked before a fully spent bot returns, so `.bot talents` on it still names the build it is on.
    if (report.free <= 0)
        return report;
    std::vector<uint32> const plan = PlanNextSteps(bot->GetClass(), report.tab, currentRanks, report.variant);
    uint32 firstUnmapped = 0;
    int32 lastFailResult = 0;
    uint32 lastFailTalent = 0;

    auto tryAddPoint = [&](int32 traitNodeId, int32 traitNodeEntryId, int32 maxRanks, uint32 talentIdForDiag, bool& outOfPoints) -> bool
    {
        WorldPackets::Traits::TraitConfig candidate = working;
        auto eit = std::find_if(candidate.Entries.begin(), candidate.Entries.end(), [&](WorldPackets::Traits::TraitEntry const& e)
        {
            return e.TraitNodeID == traitNodeId && e.TraitNodeEntryID == traitNodeEntryId;
        });
        if (eit != candidate.Entries.end())
        {
            if (eit->Rank + eit->GrantedRanks >= maxRanks)
                return false;
            ++eit->Rank;
        }
        else
        {
            WorldPackets::Traits::TraitEntry& added = candidate.Entries.emplace_back();
            added.TraitNodeID = traitNodeId;
            added.TraitNodeEntryID = traitNodeEntryId;
            added.Rank = 1;
        }

        TraitMgr::LearnResult const res = TraitMgr::ValidateConfigForCommit(candidate, bot);
        if (res != TraitMgr::LearnResult::Ok)
        {
            if (res == TraitMgr::LearnResult::NotEnoughTalentsInPrimaryTree && report.spent >= expectedTotal)
                outOfPoints = true;
            if (talentIdForDiag)
            {
                lastFailResult = int32(res);
                lastFailTalent = talentIdForDiag;
            }
            return false;
        }

        working = std::move(candidate);
        ++report.applied;
        ++report.spent;
        return true;
    };

    for (uint32 talentId : plan)
    {
        if (report.spent >= expectedTotal)
            break;
        ResolvedNode const* found = FindStepNode(cache, talentId);
        if (!found)
        {
            if (!firstUnmapped)
                firstUnmapped = talentId;
            continue;
        }
        ResolvedNode const& rn = *found;
        bool outOfPoints = false;
        tryAddPoint(rn.traitNodeId, rn.traitNodeEntryId, rn.maxRanks, talentId, outOfPoints);
        if (outOfPoints)
            break;
    }

    if (report.spent < expectedTotal)
    {
        std::vector<FallbackNode> const ordered = OrderFallbackNodes(cache.fallbackNodes, report.tab);
        auto runFallbackTabPass = [&](bool mainTabOnly)
        {
            while (report.spent < expectedTotal)
            {
                uint32 passApplied = 0;
                for (FallbackNode const& fn : ordered)
                {
                    if ((fn.tab == report.tab) != mainTabOnly)
                        continue;
                    while (report.spent < expectedTotal)
                    {
                        bool outOfPoints = false;
                        if (!tryAddPoint(fn.traitNodeId, fn.traitNodeEntryId, fn.maxRanks, 0, outOfPoints))
                            break;
                        ++passApplied;
                    }
                    if (report.spent >= expectedTotal)
                        break;
                }
                if (passApplied == 0)
                    break;
            }
        };
        runFallbackTabPass(true);
        runFallbackTabPass(false);
    }

    // A respec commits only when it placed a point: an order that cannot place one leaves the old build.
    if (report.applied > 0)
    {
        report.respecced = reset;
        countTabs(working);
        report.free = std::max<int32>(0, expectedTotal - report.spent);
        bot->UpdateTraitConfig(std::move(working), 0, false);
        if (roleTree >= 0 && RoleTreeDone(forced, roleTree, report.tabCounts[0], report.tabCounts[1], report.tabCounts[2]))
            SetRoleTree(bot->GetGUID().GetCounter(), -1);
        TC_LOG_INFO("tortoisebots", "talents: {} spent {} point(s) in {}{} ({}/{}/{}, total {}/{}) on {}",
            bot->GetName(), report.applied, SpecName(bot->GetClass(), report.tab), report.variant ? " (tank build)" : "",
            report.tabCounts[0], report.tabCounts[1], report.tabCounts[2],
            report.spent, expectedTotal, why ? why : "sync");
    }
    else if (report.free > 0)
    {
        TC_LOG_WARN("tortoisebots", "talents: {} ({}) spent 0/{} free (spec {}, unmapped={}, failTalent={}, failRes={})",
            bot->GetName(), why ? why : "sync", report.free, SpecName(bot->GetClass(), report.tab),
            firstUnmapped, lastFailTalent, lastFailResult);
    }

    return report;
}

} // namespace

std::vector<SpentTalent> ReadSpentTalents(Player* bot)
{
    std::vector<SpentTalent> rows;
    if (!bot)
        return rows;
    int32 const activeConfigId = *bot->m_activePlayerData->ActiveCombatTraitConfigID;
    UF::TraitConfig const* stored = activeConfigId ? bot->GetTraitConfig(activeConfigId) : nullptr;
    if (!stored)
        return rows;

    // The stored config is the update-field form; the packet form is the one with the readable entry list (as ApplyTalents does).
    WorldPackets::Traits::TraitConfig config(*stored);
    ClassTalentCache const& cache = CacheForClass(bot->GetClass());
    rows.reserve(config.Entries.size());
    for (WorldPackets::Traits::TraitEntry const& entry : config.Entries)
    {
        if (entry.Rank <= 0)
            continue;

        SpentTalent row;
        row.node = uint32(entry.TraitNodeID);
        row.rank = uint32(entry.Rank);
        auto tab = cache.nodeTab.find(entry.TraitNodeID);
        if (tab != cache.nodeTab.end())
            row.tab = tab->second;
        auto node = cache.nodeById.find(entry.TraitNodeID);
        if (node != cache.nodeById.end())
            row.maxRank = uint32(std::max(0, node->second.maxRanks));

        auto talent = cache.nodeToTalent.find(entry.TraitNodeID);
        if (talent != cache.nodeToTalent.end())
        {
            row.id = talent->second;
            row.fromTalentTable = true;
            if (TalentEntry const* tal = sTalentStore.LookupEntry(row.id))
            {
                row.spellId = tal->SpellID;
                if (!row.spellId)
                    for (uint32 rankSpell : tal->SpellRank)
                        if (rankSpell)
                        {
                            row.spellId = rankSpell;
                            break;
                        }
            }
        }
        else
        {
            // A Forever-only talent: no Talent.db2 row, so its trait node id and the node entry's own spell are the identity.
            row.id = row.node;
            auto spell = cache.nodeSpell.find(entry.TraitNodeID);
            if (spell != cache.nodeSpell.end())
                row.spellId = spell->second;
        }

        if (row.spellId)
            if (SpellInfo const* spell = sSpellMgr->GetSpellInfo(row.spellId, DIFFICULTY_NONE))
                row.name = TbSpellHelpers::SpellName(spell);
        rows.push_back(std::move(row));
    }

    std::sort(rows.begin(), rows.end(), [](SpentTalent const& a, SpentTalent const& b)
    {
        if (a.tab != b.tab)
            return a.tab < b.tab;
        return a.node < b.node;
    });
    return rows;
}

void LoadConfig()
{
    g_enabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.AutoTalentsOnLevel", true), std::memory_order_relaxed);
    g_censusSpec.store(sConfigMgr->GetBoolDefault("TortoiseBots.Pool.CensusSpec", true), std::memory_order_relaxed);
}

void LogStartupSelfCheck()
{
    static uint8 const kClasses[] = { 1, 2, 3, 4, 5, 7, 8, 9, 11 };
    std::ostringstream ss;
    for (size_t i = 0; i < sizeof(kClasses) / sizeof(kClasses[0]); ++i)
    {
        uint8 const cls = kClasses[i];
        ClassTalentCache const& cache = CacheForClass(cls);
        // The three tab builds (variant 0) give 3 x 51; a second build of a tab (the druid's bear) is counted on its own.
        size_t mapped = 0, total = 0, variantMapped = 0, variantTotal = 0;
        for (TalentStep const& step : kBuildSteps)
        {
            if (step.classId != cls)
                continue;
            bool const found = FindStepNode(cache, step.talentId) != nullptr;
            (step.variant ? variantTotal : total) += step.ranks;
            if (found)
                (step.variant ? variantMapped : mapped) += step.ranks;
        }
        if (i)
            ss << ' ';
        ss << "cls" << unsigned(cls) << '=' << mapped << '/' << total;
        if (variantTotal)
            ss << " cls" << unsigned(cls) << "-tank=" << variantMapped << '/' << variantTotal;
    }
    TC_LOG_INFO("server.loading", "TortoiseBots: talents self-check: {}", ss.str());
}

void SetRoleTree(uint64_t guidLow, int tab)
{
    std::lock_guard<std::mutex> lock(g_roleTreeMutex);
    if (tab < 0 || tab > 2)
        g_roleTrees.erase(guidLow);
    else
        g_roleTrees[guidLow] = static_cast<int8>(tab);
}

int RoleTree(uint64_t guidLow)
{
    std::lock_guard<std::mutex> lock(g_roleTreeMutex);
    auto const it = g_roleTrees.find(guidLow);
    return it != g_roleTrees.end() ? it->second : -1;
}

bool Enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

bool PoolCensusSpecEnabled()
{
    return g_censusSpec.load(std::memory_order_relaxed);
}

uint32_t Sync(Player* bot, char const* why)
{
    return ApplyTalents(bot, why, false, false).applied;
}

TalentsReport Apply(Player* bot, bool reset)
{
    TalentsReport const report = ApplyTalents(bot, reset ? "respec" : "talents", true, reset);
    if (report.applied > 0 || report.respecced)
        autogear::RefitRecordedGearMode(bot);
    return report;
}

std::string Describe(Player* bot, TalentsReport const& report)
{
    std::ostringstream out;
    if (report.respecced)
        out << "reset and ";
    out << "spent " << report.applied << " point(s)";
    if (bot && report.tab >= 0)
        out << " in " << SpecName(bot->GetClass(), report.tab) << (report.variant ? " (tank build)" : "");
    out << " (" << report.tabCounts[0] << "/" << report.tabCounts[1] << "/" << report.tabCounts[2] << "), " << report.free << " free";
    return out.str();
}

bool HandleTalentsCommand(ChatHandler* handler, Trinity::ChatCommands::Tail args)
{
    if (!BotMgr::Instance().Enabled())
    {
        handler->PSendSysMessage("TortoiseBots: module is disabled.");
        handler->SetSentErrorMessage(true);
        return false;
    }

    std::istringstream iss{ std::string(args) };
    std::string name;
    if (!(iss >> name))
    {
        handler->PSendSysMessage("TortoiseBots: usage: .tb talents <bot>");
        handler->SetSentErrorMessage(true);
        return false;
    }

    if (!normalizePlayerName(name))
    {
        handler->PSendSysMessage("TortoiseBots: invalid character name.");
        handler->SetSentErrorMessage(true);
        return false;
    }

    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
    Player* bot = guid.IsEmpty() ? nullptr : ObjectAccessor::FindPlayer(guid);
    if (!bot || !BotMgr::Instance().IsBot(guid))
    {
        handler->PSendSysMessage("TortoiseBots: bot '%s' is not online.", name.c_str());
        handler->SetSentErrorMessage(true);
        return false;
    }

    TalentsReport const r = ApplyTalents(bot, "command", true, false);
    autogear::RefitRecordedGearMode(bot);
    if (r.tab < 0)
    {
        handler->PSendSysMessage("TortoiseBots: %s (level %u): spec=none spent=%d (%d/%d/%d) free=%d applied=%u.",
            bot->GetName().c_str(), uint32(bot->GetLevel()),
            r.spent, r.tabCounts[0], r.tabCounts[1], r.tabCounts[2],
            r.free, r.applied);
    }
    else
    {
        handler->PSendSysMessage("TortoiseBots: %s (level %u): spec=%s (tab %d) spent=%d (%d/%d/%d) free=%d applied=%u.",
            bot->GetName().c_str(), uint32(bot->GetLevel()),
            SpecName(bot->GetClass(), r.tab), r.tab,
            r.spent, r.tabCounts[0], r.tabCounts[1], r.tabCounts[2],
            r.free, r.applied);
    }
    return true;
}

} // namespace talents
} // namespace TortoiseBots
