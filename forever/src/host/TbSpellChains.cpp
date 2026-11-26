#include "host/TbSpellChains.h"

#include "DB2Stores.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TbBotMgr.h"
#include "Trainer.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace
{
using namespace TortoiseBots::spells;

struct TrainerLinkStats
{
    uint32 seen = 0, accepted = 0;
    uint32 notClassTrainer = 0, missingSpell = 0, noFamilyFlags = 0, notSameClassLine = 0;
    uint32 familyDiffers = 0, flagsDiffer = 0, shapeDiffers = 0, levelNotLower = 0;
};

struct ChainTable
{
    std::unordered_map<uint32, TortoiseBots::spells::SpellChainNode> nodes;
    std::vector<SpellChainList> chains;
    std::vector<std::vector<uint32>> quarantined;
    std::vector<std::vector<uint32>> lost;
    struct Rejected { uint32 required, taught; char const* why; };
    std::vector<Rejected> rejected;
    TrainerLinkStats trainer;
    uint32 coreLinks = 0, skillLinks = 0, trainerLinks = 0, quarantinedSpells = 0, disagree = 0;
    std::string summary;
};

std::atomic<ChainTable const*> g_chains{nullptr};
std::atomic<bool> g_storeReady{false};
std::mutex g_initMutex;

std::vector<std::pair<uint32, std::set<uint32>>> ClassSkillLines(uint32 classId)
{
    std::vector<std::pair<uint32, std::set<uint32>>> lines;
    if (classId < 1 || classId > 32)
        return lines;
    uint32 const classBit = 1u << (classId - 1);
    for (SkillLineEntry const* line : sSkillLineStore)
    {
        if (!line || line->CategoryID != SKILL_CATEGORY_CLASS)
            continue;
        bool classLine = false;
        for (SkillRaceClassInfoEntry const* info : sDB2Manager.GetSkillRaceClassInfo(line->ID))
            if (info->ClassMask && (uint32(info->ClassMask) & classBit))
                classLine = true;
        if (!classLine)
            continue;
        std::set<uint32> spells;
        if (std::vector<SkillLineAbilityEntry const*> const* abilities = sDB2Manager.GetSkillLineAbilitiesBySkill(line->ID))
            for (SkillLineAbilityEntry const* row : *abilities)
                if (row->Spell > 0 && (!row->ClassMask || (uint32(row->ClassMask) & classBit)))
                    spells.insert(uint32(row->Spell));
        lines.emplace_back(line->ID, std::move(spells));
    }
    return lines;
}

struct TrainerLinkResult
{
    std::vector<SpellChainLink> links;
    TrainerLinkStats stats;
    std::vector<ChainTable::Rejected> rejected;
};

TrainerLinkResult TrainerLinks(bool strict)
{
    TrainerLinkResult result;
    std::map<uint32, std::vector<std::pair<uint32, std::set<uint32>>>> classLines;
    std::set<std::tuple<uint32, uint32, uint32>> seen;
    for (auto const& [trainerId, trainer] : sObjectMgr->GetTrainers())
    {
        uint32 const mask = trainer.GetClassMask();
        bool const classTrainer = trainer.GetType() == Trainer::Type::None && mask && (mask & (mask - 1)) == 0;
        uint32 classId = 0;
        if (classTrainer)
            while (!((mask >> classId) & 1u))
                ++classId;
        ++classId;
        for (Trainer::Spell const& spell : trainer.GetSpells())
            for (uint32 required : spell.ReqAbility)
            {
                if (!required || !seen.insert({ classTrainer ? mask : 0u, required, spell.SpellId }).second)
                    continue;
                TrainerLinkStats& st = result.stats;
                ++st.seen;
                auto reject = [&](uint32& counter, char const* why)
                {
                    ++counter;
                    result.rejected.push_back({ required, spell.SpellId, why });
                };
                if (strict && !classTrainer)
                {
                    reject(st.notClassTrainer, "not a class trainer");
                    continue;
                }
                SpellInfo const* const lower = sSpellMgr->GetSpellInfo(required, DIFFICULTY_NONE);
                SpellInfo const* const higher = sSpellMgr->GetSpellInfo(spell.SpellId, DIFFICULTY_NONE);
                if (!lower || !higher)
                {
                    ++st.missingSpell;
                    continue;
                }
                bool const flagsZero = !lower->SpellFamilyFlags[0] && !lower->SpellFamilyFlags[1] && !lower->SpellFamilyFlags[2] && !lower->SpellFamilyFlags[3];
                if (strict && flagsZero)
                {
                    reject(st.noFamilyFlags, "no family flags");
                    continue;
                }
                if (strict)
                {
                    auto found = classLines.find(classId);
                    if (found == classLines.end())
                        found = classLines.emplace(classId, ClassSkillLines(classId)).first;
                    bool sameLine = false;
                    for (auto const& [lineId, spells] : found->second)
                        if (spells.count(required) && spells.count(spell.SpellId))
                            sameLine = true;
                    if (!sameLine)
                    {
                        reject(st.notSameClassLine, "not in one class skill line");
                        continue;
                    }
                }
                if (lower->SpellFamilyName == 0 || lower->SpellFamilyName != higher->SpellFamilyName)
                {
                    reject(st.familyDiffers, "family differs");
                    continue;
                }
                if (lower->SpellFamilyFlags[0] != higher->SpellFamilyFlags[0] || lower->SpellFamilyFlags[1] != higher->SpellFamilyFlags[1] ||
                    lower->SpellFamilyFlags[2] != higher->SpellFamilyFlags[2] || lower->SpellFamilyFlags[3] != higher->SpellFamilyFlags[3])
                {
                    reject(st.flagsDiffer, "family flags differ");
                    continue;
                }
                bool sameShape = lower->GetEffects().size() == higher->GetEffects().size();
                for (size_t i = 0; sameShape && i < lower->GetEffects().size(); ++i)
                {
                    SpellEffectInfo const& a = lower->GetEffects()[i];
                    SpellEffectInfo const& b = higher->GetEffects()[i];
                    sameShape = a.Effect == b.Effect && a.ApplyAuraName == b.ApplyAuraName && a.TargetA.GetTarget() == b.TargetA.GetTarget() &&
                        a.TargetB.GetTarget() == b.TargetB.GetTarget();
                }
                if (!sameShape)
                {
                    reject(st.shapeDiffers, "effect shape differs");
                    continue;
                }
                if (lower->SpellLevel >= higher->SpellLevel)
                {
                    reject(st.levelNotLower, "required spell level not lower");
                    continue;
                }
                ++st.accepted;
                result.links.push_back({ required, spell.SpellId, SpellChainSource::Trainer });
            }
    }
    return result;
}

std::string SpellNameOf(uint32 id)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(id, DIFFICULTY_NONE);
    return info && info->SpellName && (*info->SpellName)[LOCALE_enUS] ? (*info->SpellName)[LOCALE_enUS] : "?";
}

ChainTable const* BuildChainTable()
{
    auto* table = new ChainTable();
    std::vector<SpellChainLink> links;

    sSpellMgr->ForEachSpellInfo([&](SpellInfo const* info)
    {
        if (info && info->Difficulty == DIFFICULTY_NONE && info->ChainEntry && info->ChainEntry->prev)
        {
            links.push_back({ info->ChainEntry->prev->Id, info->Id, SpellChainSource::Core });
            ++table->coreLinks;
        }
    });

    for (SkillLineAbilityEntry const* row : sSkillLineAbilityStore)
    {
        if (!row || row->SupercedesSpell <= 0 || row->Spell <= 0)
            continue;
        if (!sSpellMgr->GetSpellInfo(uint32(row->SupercedesSpell), DIFFICULTY_NONE) || !sSpellMgr->GetSpellInfo(uint32(row->Spell), DIFFICULTY_NONE))
            continue;
        links.push_back({ uint32(row->SupercedesSpell), uint32(row->Spell), SpellChainSource::SkillLine });
        ++table->skillLinks;
    }

    // SkillLineAbility has no SupercedesSpell links for 1.12 priest spells, while trainer ReqAbility names the previous rank.
    TrainerLinkResult strict = TrainerLinks(true);
    table->trainer = strict.stats;
    table->rejected = strict.rejected;
    table->trainerLinks = strict.stats.accepted;
    std::vector<SpellChainLink> strictLinks = links;
    strictLinks.insert(strictLinks.end(), strict.links.begin(), strict.links.end());
    SpellChainResult built = MaterializeSpellChains(strictLinks);

    {
        TrainerLinkResult loose = TrainerLinks(false);
        std::vector<SpellChainLink> looseLinks = links;
        looseLinks.insert(looseLinks.end(), loose.links.begin(), loose.links.end());
        SpellChainResult const looseBuilt = MaterializeSpellChains(looseLinks);
        std::set<std::vector<uint32>> have;
        for (SpellChainList const& chain : built.chains)
            have.insert(chain.ids);
        for (SpellChainList const& chain : looseBuilt.chains)
            if (!have.count(chain.ids))
                table->lost.push_back(chain.ids);
    }

    for (SpellChainList& chain : built.chains)
    {
        for (uint32 i = 0; i < chain.ids.size(); ++i)
        {
            TortoiseBots::spells::SpellChainNode node;
            node.rank = i + 1;
            node.first = chain.ids.front();
            node.last = chain.ids.back();
            node.prev = i ? chain.ids[i - 1] : 0;
            node.next = i + 1 < chain.ids.size() ? chain.ids[i + 1] : 0;
            if (SpellInfo const* cur = sSpellMgr->GetSpellInfo(chain.ids[i], DIFFICULTY_NONE))
                if (cur->ChainEntry && cur->ChainEntry->rank != node.rank)
                    ++table->disagree;
            table->nodes[chain.ids[i]] = node;
        }
    }
    table->chains = std::move(built.chains);
    table->quarantined = std::move(built.quarantined);
    for (std::vector<uint32> const& component : table->quarantined)
    {
        table->quarantinedSpells += uint32(component.size());
        std::string ids;
        for (uint32 id : component)
            ids += std::to_string(id) + ":" + SpellNameOf(id) + " ";
        TC_LOG_INFO("server.loading", "TortoiseBots: spell chains: quarantined component (no rank for any of its spells): {}", ids);
    }

    TrainerLinkStats const& t = table->trainer;
    std::ostringstream out;
    out << table->chains.size() << " chains, " << table->nodes.size() << " ranked spells; links " << table->coreLinks << " core + " << table->skillLinks
        << " skill-line + " << table->trainerLinks << " trainer; trainer links seen " << t.seen << ", accepted " << t.accepted << ", rejected: not a class trainer "
        << t.notClassTrainer << ", no family flags " << t.noFamilyFlags << ", not in one class skill line " << t.notSameClassLine << ", family differs " << t.familyDiffers
        << ", flags differ " << t.flagsDiffer << ", effect shape differs " << t.shapeDiffers << ", level not lower " << t.levelNotLower << " (spell missing " << t.missingSpell
        << "); quarantined components " << table->quarantined.size() << " (" << table->quarantinedSpells << " spells); rank differences " << table->disagree
        << "; chains lost by the same-line rule " << table->lost.size();
    table->summary = out.str();
    TC_LOG_INFO("server.loading", "TortoiseBots: spell chains: {}", table->summary);
    return table;
}
} // namespace

namespace TortoiseBots::spells
{
void MarkStoreReady()
{
    g_storeReady.store(true, std::memory_order_release);
}

void Init()
{
    if (!g_storeReady.load(std::memory_order_acquire))
        return;
    if (g_chains.load(std::memory_order_acquire))
        return;
    if (!TortoiseBots::BotMgr::Instance().Enabled())
        return;

    std::lock_guard lock(g_initMutex);
    if (g_chains.load(std::memory_order_relaxed))
        return;
    g_chains.store(BuildChainTable(), std::memory_order_release);
}

SpellChainNode const* NodeOf(uint32 spellId)
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    if (!table)
        return nullptr;
    auto const found = table->nodes.find(spellId);
    return found == table->nodes.end() ? nullptr : &found->second;
}

uint32 RankOf(uint32 spellId)
{
    SpellChainNode const* const node = NodeOf(spellId);
    return node ? node->rank : 0;
}

uint32 FirstRank(uint32 spellId)
{
    SpellChainNode const* const node = NodeOf(spellId);
    return node ? node->first : 0;
}

uint32 NextRank(uint32 spellId)
{
    SpellChainNode const* const node = NodeOf(spellId);
    return node ? node->next : 0;
}

uint32 PrevRank(uint32 spellId)
{
    SpellChainNode const* const node = NodeOf(spellId);
    return node ? node->prev : 0;
}

uint32 LastRank(uint32 spellId)
{
    SpellChainNode const* const node = NodeOf(spellId);
    return node ? node->last : 0;
}

bool ShareChain(uint32 a, uint32 b)
{
    SpellChainNode const* const na = NodeOf(a);
    SpellChainNode const* const nb = NodeOf(b);
    return na && nb && na->first == nb->first;
}

bool IsHigherRank(uint32 spellId, uint32 otherId)
{
    SpellChainNode const* const na = NodeOf(spellId);
    SpellChainNode const* const nb = NodeOf(otherId);
    return na && nb && na->first == nb->first && na->rank > nb->rank;
}

void ForEachChain(std::function<void(SpellChainList const&)> const& fn)
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    if (!table)
        return;
    for (SpellChainList const& chain : table->chains)
        fn(chain);
}

void ForEachRejectedTrainerLink(std::function<void(uint32, uint32, char const*)> const& fn)
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    if (!table)
        return;
    for (ChainTable::Rejected const& r : table->rejected)
        fn(r.required, r.taught, r.why);
}

void ForEachQuarantinedComponent(std::function<void(std::vector<uint32> const&)> const& fn)
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    if (table)
        for (std::vector<uint32> const& component : table->quarantined)
            fn(component);
}

void ForEachLostChain(std::function<void(std::vector<uint32> const&)> const& fn)
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    if (table)
        for (std::vector<uint32> const& chain : table->lost)
            fn(chain);
}

std::string Summary()
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    return table ? table->summary : std::string("no chain table");
}

std::set<uint32> ClassLineSpells(uint32 classId)
{
    std::set<uint32> spells;
    for (auto const& [lineId, lineSpells] : ClassSkillLines(classId))
        spells.insert(lineSpells.begin(), lineSpells.end());
    return spells;
}

SpellChainResult MaterializeSpellChains(std::vector<SpellChainLink> const& links)
{
    SpellChainResult result;
    std::map<uint32, std::set<uint32>> succ, pred;
    std::map<std::pair<uint32, uint32>, uint8> edgeSources;
    std::set<uint32> nodes;
    for (SpellChainLink const& link : links)
    {
        succ[link.lower].insert(link.higher);
        pred[link.higher].insert(link.lower);
        edgeSources[{ link.lower, link.higher }] |= link.source;
        nodes.insert(link.lower);
        nodes.insert(link.higher);
    }
    std::map<uint32, uint32> component;
    std::vector<std::vector<uint32>> members;
    for (uint32 start : nodes)
    {
        if (component.count(start))
            continue;
        uint32 const index = uint32(members.size());
        members.emplace_back();
        std::vector<uint32> stack{ start };
        component[start] = index;
        while (!stack.empty())
        {
            uint32 const id = stack.back();
            stack.pop_back();
            members[index].push_back(id);
            for (auto const* map : { &succ, &pred })
            {
                auto const found = map->find(id);
                if (found == map->end())
                    continue;
                for (uint32 other : found->second)
                    if (component.emplace(other, index).second)
                        stack.push_back(other);
            }
        }
    }
    for (std::vector<uint32>& ids : members)
    {
        std::sort(ids.begin(), ids.end());
        bool straight = true;
        std::vector<uint32> starts;
        for (uint32 id : ids)
        {
            auto const s = succ.find(id);
            auto const p = pred.find(id);
            if ((s != succ.end() && s->second.size() > 1) || (p != pred.end() && p->second.size() > 1))
                straight = false;
            if (p == pred.end())
                starts.push_back(id);
        }
        std::vector<uint32> order;
        if (straight && starts.size() == 1)
        {
            for (uint32 cur = starts[0]; order.size() <= ids.size();)
            {
                order.push_back(cur);
                auto const s = succ.find(cur);
                if (s == succ.end())
                    break;
                cur = *s->second.begin();
            }
        }
        if (!straight || starts.size() != 1 || order.size() != ids.size())
        {
            result.quarantined.push_back(std::move(ids));
            continue;
        }
        uint8 sources = 0;
        for (size_t i = 0; i + 1 < order.size(); ++i)
            sources |= edgeSources[{ order[i], order[i + 1] }];
        result.chains.push_back({ std::move(order), sources });
    }
    std::sort(result.chains.begin(), result.chains.end(), [](SpellChainList const& a, SpellChainList const& b) { return a.ids.front() < b.ids.front(); });
    std::sort(result.quarantined.begin(), result.quarantined.end());
    return result;
}

std::vector<std::string> SelfTest()
{
    using L = SpellChainLink;
    std::vector<std::string> lines;
    struct Case
    {
        char const* name;
        std::vector<L> links;
        std::vector<std::vector<uint32>> chains;
        std::vector<std::vector<uint32>> quarantined;
    };
    uint8 const C = SpellChainSource::Core, K = SpellChainSource::SkillLine, T = SpellChainSource::Trainer;
    std::vector<Case> cases = {
        { "straight chain from two sources (core 1>2, trainer 2>3)", { { 1, 2, C }, { 2, 3, T } }, { { 1, 2, 3 } }, {} },
        { "trainer link extends a partial core chain below its first rank (skill 10>11, core 11>12)", { { 11, 12, C }, { 10, 11, K } }, { { 10, 11, 12 } }, {} },
        { "same link from two sources (core and trainer 21>22)", { { 21, 22, C }, { 21, 22, T } }, { { 21, 22 } }, {} },
        { "fork (31>32, 31>33)", { { 31, 32, C }, { 31, 33, T } }, {}, { { 31, 32, 33 } } },
        { "join (41>43, 42>43)", { { 41, 43, C }, { 42, 43, T } }, {}, { { 41, 42, 43 } } },
        { "cycle of three (51>52>53>51)", { { 51, 52, T }, { 52, 53, T }, { 53, 51, T } }, {}, { { 51, 52, 53 } } },
        { "order conflict between two sources (61>62 core, 62>61 trainer)", { { 61, 62, C }, { 62, 61, T } }, {}, { { 61, 62 } } },
        { "self link (71>71)", { { 71, 71, T } }, {}, { { 71 } } },
        { "a good chain next to a cycle: only the cycle is quarantined", { { 81, 82, C }, { 82, 83, T }, { 91, 92, T }, { 92, 91, T } }, { { 81, 82, 83 } }, { { 91, 92 } } },
        { "a conflict inside a longer chain quarantines the whole component (101>102>103, 102>104)", { { 101, 102, C }, { 102, 103, C }, { 102, 104, T } }, {}, { { 101, 102, 103, 104 } } },
    };
    for (Case const& c : cases)
    {
        SpellChainResult const r = MaterializeSpellChains(c.links);
        std::vector<std::vector<uint32>> chains;
        for (SpellChainList const& chain : r.chains)
            chains.push_back(chain.ids);
        std::set<uint32> covered;
        for (auto const& ids : chains)
            covered.insert(ids.begin(), ids.end());
        for (auto const& ids : r.quarantined)
            covered.insert(ids.begin(), ids.end());
        bool allCovered = true;
        for (L const& link : c.links)
            allCovered = allCovered && covered.count(link.lower) && covered.count(link.higher);
        bool const pass = chains == c.chains && r.quarantined == c.quarantined && allCovered;
        lines.push_back(std::string(pass ? "PASS " : "FAIL ") + c.name + " -> " + std::to_string(chains.size()) + " chain(s), " + std::to_string(r.quarantined.size()) + " quarantined");
    }
    {
        SpellChainResult const r = MaterializeSpellChains({ { 1, 2, C }, { 2, 3, T } });
        lines.push_back(std::string(r.chains.size() == 1 && r.chains[0].sources == (C | T) ? "PASS " : "FAIL ") + "merged chain carries both source bits");
    }
    return lines;
}

uint32 ChainCount()
{
    ChainTable const* const table = g_chains.load(std::memory_order_acquire);
    return table ? uint32(table->chains.size()) : 0;
}
} // namespace TortoiseBots::spells
