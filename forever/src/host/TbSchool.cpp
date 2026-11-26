// #48: the runtime of the spell-school switch; see TbSchool.h. Core and compat only, so both builds (slice ON and OFF) compile
// it: nothing here needs the bot engine. Round 1 answers the read-out (`.tb school`); round 2 hands the engine the spell name to
// cast, and the engine's own name resolution turns it into the bot's best rank. The rotation adds no row for it: the spec's
// main-nuke action asks here through its own slot (ai/playerbot/SchoolSwitchCast.h).
#include "host/TbSchool.h"

#include "host/data/TbSchoolData.gen.h"

#include "compat/TbCompat_School.h"

#include "TbBotMgr.h"

#include "Config.h"
#include "Log.h"
#include "Timer.h"
#include "Player.h"
#include "Unit.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace school
{
namespace
{
struct SpecEntry
{
    SpecSchools schools;
    char const* spellName[ai::kSchoolCount] = {};   // the row's own name of that spell (the cast resolves the bot's rank)
};

struct Index
{
    std::map<std::pair<std::uint8_t, std::string>, SpecEntry> specs;
    std::map<std::uint32_t, std::pair<std::uint8_t, std::uint8_t>> creatures;   // entry -> (immuneMask, vulnMask)
    std::uint32_t resolved = 0;
    std::uint32_t skipped = 0;
};

// The memo's key of a unit: a guid is 128 bits (ObjectGuid.h) and has no raw 64-bit value, so the key is the core's own
// std::hash<ObjectGuid> (FNV-1a), the same key GuidKeyCompat gives the engine (compat/TbCompat_Unit.h, which needs the slice's
// pre-included core set and is not included here), 0 for the empty guid.
std::uint64_t UnitGuidKey(ObjectGuid const& guid)
{
    return guid.IsEmpty() ? 0 : std::uint64_t(std::hash<ObjectGuid>()(guid));
}

std::atomic<bool> g_enabled{ false };
std::atomic<int> g_minGainPct{ 10 };

// A published index is immutable, so an atomic load hands a map-thread reader either the previous index or the next one, never
// a half-built one, and never blocks it on the world thread's publish.
std::shared_ptr<Index const> g_index;

std::shared_ptr<Index const> CurrentIndex()
{
    return std::atomic_load(&g_index);
}

void Publish(std::shared_ptr<Index const> index)
{
    std::atomic_store(&g_index, std::move(index));
}

// The talent-spec values (PlayerTalentSpec, 1..33) whose class and tab have a row in school-nukes.csv, one bit each. The
// engine asks IsMainNuke of every cast action every tick; this atomic read refuses a healer or melee spec before the index is
// touched, so the hot path takes no lock at all.
std::atomic<std::uint64_t> g_specRows{ 0 };

bool SpecHasRows(int talentSpec)
{
    return talentSpec >= 0 && talentSpec < 64 &&
        (g_specRows.load(std::memory_order_acquire) & (std::uint64_t(1) << talentSpec)) != 0;
}

// The tab of a spec name from the CSV row's class, the inverse of ai::SpecNameOf; -1 when the name is not that class's.
int SpecTabOf(int classId, std::string const& spec)
{
    for (int tab = 0; tab < 3; ++tab)
        if (spec == ai::SpecNameOf(classId, tab))
            return tab;
    return -1;
}

// One bot's last answer. The rotation asks several times in one tick (the main nuke's own cast check and its action log) and
// each reading walks the target's auras for all seven schools; ai::MemoFresh bounds that to one reading per interval per bot.
// An aura that changes the answer (a scripted immunity) is seen within it.

// What the switch sees for one bot and one target: the spell to cast instead of the main nuke ("" = stay) and whether the target
// is immune to the main school (the cast could not land, whatever the rule picked).
struct PickAnswer
{
    std::string spell;
    bool mainImmune = false;
};

struct PickCacheEntry
{
    std::uint64_t target = 0;
    int talentSpec = 0;
    std::uint32_t atMs = 0;
    PickAnswer answer;
};

std::mutex g_pickMutex;
std::map<std::uint64_t, PickCacheEntry> g_picks;   // bot guid -> its last answer

void ClearPicks()
{
    std::lock_guard<std::mutex> lock(g_pickMutex);
    g_picks.clear();
}

// The answer the public readers hand out, computed once per bot: the caller stores it (see CachedPick).
PickAnswer ComputePick(Player const* bot, Unit const* target, int talentSpec)
{
    PickAnswer answer;
    if (!Enabled() || !bot || !target)
        return answer;
    char const* const spec = ai::SpecNameOfTalentSpec(bot->GetClass(), talentSpec);
    if (!spec || !*spec)
        return answer;
    std::shared_ptr<Index const> const index = CurrentIndex();
    if (!index)
        return answer;
    auto const itr = index->specs.find({ bot->GetClass(), spec });
    if (itr == index->specs.end())
        return answer;
    SpecEntry const& entry = itr->second;
    // A spec whose main row was skipped (or that has no rows) has no baseline for the gain test: no pick, as in PickFor.
    if (entry.schools.mainSchool < 0 || entry.schools.knownMask == 0)
        return answer;
    ai::SchoolState const state = StateOf(target);
    answer.mainImmune = (state.immuneMask & (1u << entry.schools.mainSchool)) != 0;
    int const pick = ai::PickSchool(state, entry.schools.knownMask, entry.schools.mainSchool, MinGainPct());
    if (pick != ai::kSchoolStay && entry.spellName[pick])
        answer.spell = entry.spellName[pick];
    return answer;
}

PickAnswer CachedPick(Player const* bot, Unit const* target, int talentSpec)
{
    PickAnswer answer;
    if (!Enabled() || !bot || !target || !SpecHasRows(talentSpec))
        return answer;
    std::uint64_t const botKey = UnitGuidKey(bot->GetGUID());
    std::uint64_t const targetKey = UnitGuidKey(target->GetGUID());
    std::uint32_t const now = getMSTime();

    {
        std::lock_guard<std::mutex> lock(g_pickMutex);
        auto const itr = g_picks.find(botKey);
        if (itr != g_picks.end() && ai::MemoFresh(itr->second.target, itr->second.talentSpec, itr->second.atMs,
                targetKey, talentSpec, now))
            return itr->second.answer;
    }

    // Computed outside the lock: the reading walks the target's auras and no other bot's pick waits on it.
    answer = ComputePick(bot, target, talentSpec);

    {
        std::lock_guard<std::mutex> lock(g_pickMutex);
        if (g_picks.size() > 2048)   // a long uptime with bots coming and going: drop what already expired
            for (auto itr = g_picks.begin(); itr != g_picks.end();)
            {
                if (now - itr->second.atMs >= ai::kSchoolMemoMs)
                    itr = g_picks.erase(itr);
                else
                    ++itr;
            }
        g_picks[botKey] = PickCacheEntry{ targetKey, talentSpec, now, answer };
    }
    return answer;
}

bool SchoolBit(int school, std::uint8_t& mask)
{
    if (school < 0 || school >= ai::kSchoolCount)
        return false;
    mask = std::uint8_t(mask | (1u << school));
    return true;
}
}

void LoadConfig()
{
    g_enabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.SpellSchool.Enable", false), std::memory_order_release);
    // A negative gain would switch for a school that takes less: 0 is the honest floor, and 1000 the ceiling (a percent of a
    // percent is meaningless, and the value is added to a taken percent kept in an int16).
    g_minGainPct.store(std::clamp<int>(int(sConfigMgr->GetIntDefault("TortoiseBots.SpellSchool.VulnerableMinPct", 10)), 0, 1000),
        std::memory_order_release);
    ClearPicks();
}

bool Enabled()
{
    return g_enabled.load(std::memory_order_acquire);
}

int MinGainPct()
{
    return g_minGainPct.load(std::memory_order_acquire);
}

void BuildIndex()
{
    auto index = std::make_shared<Index>();
    // The spell mirror answers nothing while the module itself is off, so a resolve would only log 22 skips at boot.
    bool const resolve = Enabled() && tbcompat::SchoolSwitchComputableCompat() && BotMgr::Instance().Enabled();

    for (data::NukeRow const& row : data::kNukes)
    {
        std::uint32_t spellId = 0;
        if (resolve)
        {
            std::uint32_t school = 0;
            if (!tbcompat::ResolveSpellByNameCompat(row.spell, spellId, school))
            {
                ++index->skipped;
                TC_LOG_WARN("tortoisebots", "TortoiseBots: spell-school switch: no spell named '{}' in the spell store; the row is skipped", row.spell);
                continue;
            }
            if (school != row.school)
            {
                ++index->skipped;
                TC_LOG_WARN("tortoisebots", "TortoiseBots: spell-school switch: '{}' is {}.csv's school {} but the store says {}; the row is skipped",
                    row.spell, row.spec, uint32(row.school), school);
                continue;
            }
            ++index->resolved;
        }

        SpecEntry& spec = index->specs[{ row.classId, row.spec }];
        spec.schools.spec = row.spec;
        if (!SchoolBit(row.school, spec.schools.knownMask))
            continue;
        if (row.order == 0)
            spec.schools.mainSchool = row.school;
        spec.spellName[row.school] = row.spell;
    }

    // A spec whose main row was skipped has no baseline for the gain test: no pick, as if the spec had no rows.
    std::uint64_t specRows = 0;
    for (auto& entry : index->specs)
    {
        SpecSchools& schools = entry.second.schools;
        if (schools.mainSchool < 0 || (schools.knownMask & (1u << schools.mainSchool)) == 0)
            schools.knownMask = 0;
        else
        {
            int const tab = SpecTabOf(entry.first.first, entry.first.second);
            if (tab >= 0)
                specRows |= std::uint64_t(1) << (entry.first.first * 3 - 2 + tab);
        }
    }
    g_specRows.store(specRows, std::memory_order_release);

    for (data::CreatureRow const& row : data::kCreatures)
        index->creatures[row.entry] = { row.immuneMask, row.vulnMask };

    std::uint32_t const specs = std::uint32_t(index->specs.size());
    std::uint32_t const creatures = std::uint32_t(index->creatures.size());
    std::uint32_t const resolved = index->resolved;
    std::uint32_t const skipped = index->skipped;
    Publish(std::move(index));
    ClearPicks();   // the names of the previous index must not outlive it

    if (resolve)
        TC_LOG_INFO("tortoisebots", "TortoiseBots: spell-school switch: {} specs, {} creature rows, {} rows resolved, {} skipped (gain {} %, switch {})",
            specs, creatures, resolved, skipped, MinGainPct(), Enabled() ? "on" : "off");
}

SpecSchools SchoolsOf(Player const* bot, int specTab)
{
    if (!bot)
        return {};
    char const* const spec = ai::SpecNameOf(bot->GetClass(), specTab);
    if (!spec || !*spec)
        return {};
    std::shared_ptr<Index const> const index = CurrentIndex();
    if (!index)
        return {};
    auto const itr = index->specs.find({ bot->GetClass(), spec });
    if (itr == index->specs.end())
        return {};
    return itr->second.schools;
}

Reading Read(Unit const* target)
{
    Reading reading;
    for (int school = 0; school < ai::kSchoolCount; ++school)
        reading.state.takenPct[school] = 100;
    if (!target)
        return reading;

    std::uint32_t const templateMask = tbcompat::TemplateSchoolImmuneMaskCompat(target);
    for (int school = 0; school < ai::kSchoolCount; ++school)
    {
        std::uint32_t const bit = 1u << school;
        bool const templateImmune = (templateMask & bit) != 0;
        bool const auraImmune = tbcompat::AuraSchoolImmuneCompat(target, school);
        if (templateImmune || auraImmune)
        {
            reading.state.immuneMask = std::uint8_t(reading.state.immuneMask | bit);
            reading.coreReading = true;
        }
        int const taken = tbcompat::SchoolTakenPctCompat(target, school);
        if (taken != 100)
            reading.coreReading = true;
        reading.state.takenPct[school] = std::int16_t(std::clamp(taken, 0, 32767));
    }

    if (!target->IsCreature())
        return reading;
    std::shared_ptr<Index const> const index = CurrentIndex();
    if (!index)
        return reading;
    auto const itr = index->creatures.find(target->GetEntry());
    if (itr == index->creatures.end())
        return reading;
    reading.dataRow = true;
    reading.state.immuneMask = std::uint8_t(reading.state.immuneMask | itr->second.first);
    for (int school = 0; school < ai::kSchoolCount; ++school)
        // +50 for a school the core shows nothing for: an aura's own number always wins over the table's.
        if ((itr->second.second & (1u << school)) && reading.state.takenPct[school] == 100)
            reading.state.takenPct[school] = 150;
    return reading;
}

ai::SchoolState StateOf(Unit const* target)
{
    return Read(target).state;
}

int PickFor(SpecSchools const& spec, Unit const* target)
{
    if (!Enabled() || !target || spec.mainSchool < 0 || spec.knownMask == 0)
        return ai::kSchoolStay;
    return ai::PickSchool(StateOf(target), spec.knownMask, spec.mainSchool, MinGainPct());
}

std::string PickSpellName(Player const* bot, Unit const* target, int talentSpec)
{
    return CachedPick(bot, target, talentSpec).spell;
}

bool MainSchoolImmune(Player const* bot, Unit const* target, int talentSpec)
{
    return CachedPick(bot, target, talentSpec).mainImmune;
}

bool IsMainNuke(Player const* bot, char const* spellName, int talentSpec)
{
    if (!Enabled() || !bot || !spellName || !*spellName)
        return false;
    // Every cast action asks this: a spec with no rows (every healer and melee spec) is refused by one atomic read, before the
    // spec name or the published index is touched.
    if (!SpecHasRows(talentSpec))
        return false;
    char const* const spec = ai::SpecNameOfTalentSpec(bot->GetClass(), talentSpec);
    if (!spec || !*spec)
        return false;
    std::shared_ptr<Index const> const index = CurrentIndex();
    if (!index)
        return false;
    auto const itr = index->specs.find({ bot->GetClass(), spec });
    if (itr == index->specs.end() || itr->second.schools.mainSchool < 0)
        return false;
    return ai::SameSpellName(itr->second.spellName[itr->second.schools.mainSchool], spellName);
}
}
}
