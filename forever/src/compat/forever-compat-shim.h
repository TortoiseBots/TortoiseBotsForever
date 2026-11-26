// cmangos names on ForeverCore (TrinityCore master). The counterpart of ai/cmangos-compat-shim.h.
//
// Read after every core header (see botpch_forever.h). Four kinds of entry, cheapest first. Add to the first kind
// that fits; a difference none of them can carry is a call-site change through the host API, not a new trick here.
//
//   1. TYPE NAMES     a type that is the same thing under another name: `using Old = New;`
//   2. SINGLETONS     cmangos writes `sObjectMgr.Foo()`, TrinityCore `sObjectMgr->Foo()`: the macro is redefined to
//                     the object itself, so the old spelling compiles.
//   3. MEMBER NAMES   a member function that only changed its name: `#define OldName NewName`. Only for names
//                     the core does not use for anything else.
//   4. FREE FUNCTIONS helpers cmangos had as free functions or macros, written here as inline functions.
//
// Every entry says what it stands for. Keep each section sorted by name.
#pragma once

#include <cstdio>
#include <tuple>

// ---------------------------------------------------------------------------------------------------------------
// 1. TYPE NAMES
// ---------------------------------------------------------------------------------------------------------------
// (`Config`, the per-file ini reader, is our own class: TbCompat_Config.h, included at the end of this file.)

// SpellEntry is not an alias: the bot brain reads spell data as public fields (`spellInfo->Effect[i]`,
// `pSpellInfo->EffectBasePoints[i]`), which SpellInfo keeps in effect rows and floats. It is our own struct with the old
// field names, filled from SpellInfo on first use (TbSpellEntry.h/.cpp). Everything that FETCHES a spell hands back the
// mirror: sSpellTemplate.LookupEntry<SpellEntry>, sSpellMgr.GetSpellEntry, spell->m_spellInfo, aura->GetSpellProto().
#include "TbSpellEntry.h"

// ItemPrototype is not an alias: the bot brain reads item data as public fields (`proto->Class`, `proto->ItemStat[i]`),
// which ItemTemplate hides behind accessors. It is our own struct with the old field names, filled from ItemTemplate once
// per item (TbItemPrototype.h/.cpp). Everything that FETCHES an item template hands back the mirror.
#include "TbItemPrototype.h"

// cmangos keeps its grid searchers and its singleton template in `MaNGOS`. The searchers are TrinityCore's
// (`Trinity::`), the singleton template is ours: one instance per type, made on first use.
namespace MaNGOS
{
    using namespace Trinity;

    template <typename T>
    class Singleton
    {
    public:
        static T& Instance()
        {
            static T instance;
            return instance;
        }

    protected:
        Singleton() = default;
    };
}
#define INSTANTIATE_SINGLETON_1(TYPE)

// ---------------------------------------------------------------------------------------------------------------
// 2. SINGLETONS
// ---------------------------------------------------------------------------------------------------------------
// (Pure singleton renames removed: call sites use native ForeverCore sObjectMgr->, sWorld->, sSpellMgr->,
// sGuildMgr->, sMapMgr->, sConfigMgr->, sBattlegroundMgr->, and ObjectAccessor::*.)

// ---------------------------------------------------------------------------------------------------------------
// 3. MEMBER NAMES
// ---------------------------------------------------------------------------------------------------------------
// (Pure member-name, call-shape, and constant-rename macros removed; call sites use native ForeverCore names.)

// Interrupt flag bits: the classic client's numbers, which is what the core's InterruptFlags/ChannelInterruptFlags columns
// carry (ForeverCore labels the same bits differently: 0x4 is Stun there, 0x8 Combat). SpellInterrupts.db2 column.
#define SPELL_INTERRUPT_FLAG_MOVEMENT     0x00000001
#define SPELL_INTERRUPT_FLAG_DAMAGE       0x00000002
#define SPELL_INTERRUPT_FLAG_INTERRUPT    0x00000004
#define SPELL_INTERRUPT_FLAG_AUTOATTACK   0x00000008
#define SPELL_INTERRUPT_FLAG_ABORT_ON_DMG 0x00000010

// Aura interrupt flag the bot tests: 0x00040000, "standing up", the classic bit (ForeverCore: SpellAuraInterruptFlags::Standing).
#define AURA_INTERRUPT_FLAG_NOT_SEATED 0x00040000

// SpellRange ids the bot compares a spell's range index with (the client's SpellRange.dbc ids on both cores).
#define SPELL_RANGE_IDX_SELF_ONLY 1
#define SPELL_RANGE_IDX_COMBAT    2
#define SPELL_RANGE_IDX_ANYWHERE  13

// The client's spell category that carries the global cooldown (SpellCategories.db2 StartRecoveryCategory).
#define SPELLCATEGORY_GLOBAL 133

// ---------------------------------------------------------------------------------------------------------------
// 4. FREE FUNCTIONS AND PROXIES
// ---------------------------------------------------------------------------------------------------------------
// Bot files carry stand-in definitions behind these guards for tools that do not see the core headers (Lens). The
// real headers are in front of every file here, so the guard is set and the stand-ins stay out.
#define MANGOS_OBJECT_GUID_H 1
#define MANGOS_OBJECTACCESSOR_H 1

// ---- spells: the old free functions over the mirror (TbSpellEntry.h) ----
// cmangos had these as free functions over a SpellEntry; the mirror answers each by asking the core (its SpellInfo), never by
// re-deriving it from the mirrored fields.
inline SpellEntry const* GetSpellEntryCompat(uint32 id) { return tbcompat::SpellProto(id); }
inline SpellEntry const* GetSpellEntryCompat(SpellInfo const* info) { return tbcompat::SpellProto(info); }
inline SpellEntry const* GetSpellEntryCompat(SpellEntry const* entry) { return entry; }
inline SpellInfo const* GetSpellInfoCompat(SpellEntry const* entry) { return tbcompat::SpellCore(entry); }
inline uint32 GetMaxSpellIdCompat() { return tbcompat::MaxSpellId(); }   // one past the highest spell id the core has

inline uint32 GetSpellCastTime(SpellEntry const* spellInfo, Spell const* spell = nullptr)
{
    return spellInfo ? spellInfo->GetCastTime(nullptr, const_cast<Spell*>(spell)) : 0;
}
inline uint32 GetSpellCastTime(SpellEntry const* spellInfo, WorldObject* caster, Spell const* spell = nullptr)
{
    return spellInfo ? spellInfo->GetCastTime(caster, const_cast<Spell*>(spell)) : 0;
}
inline int32 GetSpellDuration(SpellEntry const* spellInfo) { return spellInfo ? spellInfo->GetDuration() : 0; }
inline uint32 GetSpellRecoveryTime(SpellEntry const* spellInfo) { return spellInfo ? spellInfo->GetRecoveryTime() : 0; }
inline SpellSchoolMask GetSpellSchoolMask(SpellEntry const* spellInfo)
{
    return spellInfo && spellInfo->Core ? spellInfo->Core->GetSchoolMask() : SPELL_SCHOOL_MASK_NONE;
}
inline bool IsChanneledSpell(SpellEntry const* spellInfo) { return spellInfo && spellInfo->IsChanneledSpell(); }
inline bool IsPassiveSpell(SpellEntry const* spellInfo) { return spellInfo && spellInfo->IsPassiveSpell(); }
inline bool IsPassiveSpell(uint32 spellId) { return IsPassiveSpell(GetSpellEntryCompat(spellId)); }
inline bool IsPositiveEffect(SpellEntry const* spellInfo, uint8 effIndex)
{
    return spellInfo && effIndex < MAX_EFFECT_INDEX && spellInfo->IsPositiveEffect(SpellEffectIndex(effIndex));
}
inline bool IsPositiveSpell(SpellEntry const* spellInfo) { return spellInfo && spellInfo->IsPositiveSpell(); }
inline bool IsPositiveSpell(uint32 spellId) { return IsPositiveSpell(GetSpellEntryCompat(spellId)); }

inline bool IsNonCombatSpell(SpellEntry const* spellInfo) { return spellInfo && spellInfo->IsNonCombatSpell(); }
inline bool IsSpellHaveEffect(SpellEntry const* spellInfo, uint32 effect)
{
    return spellInfo && spellInfo->HasEffect(SpellEffects(effect));
}
inline bool IsSpellAppliesAura(SpellEntry const* spellInfo, uint32 effectMask = 0xFFFFFFFF)
{
    return spellInfo && spellInfo->IsSpellAppliesAura(effectMask);
}
inline bool IsAreaAuraEffect(uint32 effect)
{
    switch (effect)
    {
        case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
        case SPELL_EFFECT_APPLY_AREA_AURA_PET:
        case SPELL_EFFECT_APPLY_AREA_AURA_RAID:
        case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
        case SPELL_EFFECT_APPLY_AREA_AURA_ENEMY:
        case SPELL_EFFECT_APPLY_AREA_AURA_OWNER:
            return true;
        default:
            return false;
    }
}
inline bool IsNextMeleeSwingSpell(SpellEntry const* spellInfo) { return spellInfo && spellInfo->IsNextMeleeSwingSpell(); }
inline bool IsAutoRepeatRangedSpell(SpellEntry const* spellInfo)
{
    return spellInfo && spellInfo->Core && spellInfo->Core->IsAutoRepeatRangedSpell();
}
inline bool IsAutocastable(SpellEntry const* spellInfo)
{
    return spellInfo && spellInfo->Core && spellInfo->Core->IsAutocastable();
}
inline bool IsAutocastable(uint32 spellId) { return IsAutocastable(GetSpellEntryCompat(spellId)); }

// The item's template. cmangos asked the item (`item->GetProto()`); ForeverCore names the fetch after the template, and
// the bot brain then reads the old fields, so here the template is turned into the mirror (TbItemPrototype.h). The same
// spelling exists in ai/cmangos-compat-shim.h, so the call sites read the same on both cores. A null item was a crash
// before and is nullptr now.
inline ItemPrototype const* GetItemProtoCompat(Item const* item) { return item ? tbcompat::ItemProto(item->GetTemplate()) : nullptr; }

// Back to the core's record for the core functions that want an ItemTemplate const* and are handed a mirror (CanUseItem
// and friends), and for an item whose template is all that is wanted.
inline ItemTemplate const* GetItemTemplateCompat(ItemPrototype const* proto) { return tbcompat::ItemTpl(proto); }
inline ItemTemplate const* GetItemTemplateCompat(Item const* item) { return item ? item->GetTemplate() : nullptr; }

// The item template by entry, in the spelling the shared bot code uses on both cores; here the entry is answered by the
// mirror table (TbItemPrototype.h). Same as the Turtle shim's helper.
inline ItemPrototype const* GetItemProtoByIdCompat(uint32 entry) { return tbcompat::ItemProto(entry); }

// Whether a bot may accept the item for equipping, rolling need, buying or generating. A mirror is incomplete when a
// client table the core reads had no row for the item (TbItemPrototype.h); the core itself aborts in
// Player::_ApplyWeaponDamage on a weapon whose item level has no damage row, so an incomplete item is never a candidate.
inline bool IsItemProtoUsableCompat(ItemPrototype const* proto) { return proto && !proto->Incomplete; }

// A unit's movement state, in the spelling the shared bot code uses on both cores; ForeverCore names the member isMoving().
// The same helper exists in ai/cmangos-compat-shim.h. A null unit crashed before and is false now.
inline bool IsMovingCompat(Unit const* unit) { return unit && unit->isMoving(); }

// ---- SQL store objects ----
// cmangos keeps items, creature templates and game object templates in store objects with LookupEntry/GetMaxEntry;
// ForeverCore asks ObjectMgr for the same records. GetMaxEntry is "one past the largest id used as a loop bound"
// (every bot caller loops `id < GetMaxEntry()` and takes nullptr for a hole); the bound is cached for the loaded
// store and refreshed when the number of records changes.
template <typename Container>
class CmangosMaxEntryCache
{
public:
    uint32 Get(Container const& store) const
    {
        if (store.size() != _size)
        {
            uint32 upper = 0;
            for (auto const& entry : store)
                upper = std::max(upper, entry.first + 1);
            _size = store.size();
            _upper = upper;
        }
        return _upper;
    }

private:
    mutable size_t _size = std::numeric_limits<size_t>::max();
    mutable uint32 _upper = 0;
};

struct CmangosItemStorageProxy
{
    // cmangos returned its own ItemPrototype; the bot brain reads the old fields, so the proxy hands back our mirror.
    template <typename T = ItemPrototype>
    T const* LookupEntry(uint32 id) const { return tbcompat::ItemProto(id); }
    uint32 GetMaxEntry() const { return _max.Get(sObjectMgr->GetItemTemplateStore()); }

private:
    mutable CmangosMaxEntryCache<ItemTemplateContainer> _max;
};
inline CmangosItemStorageProxy sItemStorage;

struct CmangosCreatureStorageProxy
{
    template <typename T = CreatureTemplate>
    T const* LookupEntry(uint32 id) const { return sObjectMgr->GetCreatureTemplate(id); }
    uint32 GetMaxEntry() const { return _max.Get(sObjectMgr->GetCreatureTemplates()); }

private:
    mutable CmangosMaxEntryCache<CreatureTemplateContainer> _max;
};
inline CmangosCreatureStorageProxy sCreatureStorage;

struct CmangosGOStorageProxy
{
    template <typename T = GameObjectTemplate>
    T const* LookupEntry(uint32 id) const { return sObjectMgr->GetGameObjectTemplate(id); }
    uint32 GetMaxEntry() const { return _max.Get(sObjectMgr->GetGameObjectTemplates()); }

private:
    mutable CmangosMaxEntryCache<GameObjectTemplateContainer> _max;
};
inline CmangosGOStorageProxy sGOStorage;

#ifndef M_PI_F
#define M_PI_F float(M_PI)
#endif

// cmangos WorldTimer: milliseconds since the server started.
struct WorldTimer
{
    static uint32 getMSTime() { return ::getMSTime(); }
    static uint32 getMSTimeDiff(uint32 oldTime, uint32 newTime) { return ::getMSTimeDiff(oldTime, newTime); }
};

// sSpellTemplate: cmangos's spell DBC store object. ForeverCore's SpellMgr answers the same question; the spell data for the
// base difficulty is the one entry cmangos had, and the bot brain reads the old fields, so the proxy hands back the mirror
// (TbSpellEntry.h). GetMaxEntry is one past the highest spell id the core has (cmangos's `id < GetMaxEntry()` loop bound),
// which the mirror computes on first use.
struct CmangosSpellTemplateProxy
{
    template <typename T = SpellEntry>
    T const* LookupEntry(uint32 id) const { return tbcompat::SpellProto(id); }
    uint32 GetMaxEntry() const { return tbcompat::MaxSpellId(); }
};
#undef sSpellTemplate
#define sSpellTemplate (CmangosSpellTemplateProxy())

// cmangos also exposed the store as a pointer (GetSpellStore()); the bot iterates every spell through it.
inline CmangosSpellTemplateProxy* GetSpellStore()
{
    static CmangosSpellTemplateProxy store;
    return &store;
}

// sLog: cmangos logged with printf formats through `sLog.outX(...)`. ForeverCore logs through `sLog->OutMessage`
// with a named logger and std::format placeholders: "server" is the server log and "sql.sql" the DB-error log, the
// two files cmangos wrote those levels to. The proxy formats the old line here and hands it to the core logger as
// one argument, so sink, text and severity stay the same. Level: cmangos basic/string/info -> INFO, detail/debug
// -> DEBUG (both hidden at the shipped Logger.server=3, as cmangos's log level 2/3 is), error -> ERROR.
struct CmangosLogProxy
{
    void outBasic() const { LogAt(LOG_LEVEL_INFO, "server", ""); }
    template <typename... Args> void outBasic(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_INFO, "server", fmt, args...); }
    void outDebug() const { LogAt(LOG_LEVEL_DEBUG, "server", ""); }
    template <typename... Args> void outDebug(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_DEBUG, "server", fmt, args...); }
    void outDetail() const { LogAt(LOG_LEVEL_DEBUG, "server", ""); }
    template <typename... Args> void outDetail(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_DEBUG, "server", fmt, args...); }
    void outError() const { LogAt(LOG_LEVEL_ERROR, "server", ""); }
    template <typename... Args> void outError(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_ERROR, "server", fmt, args...); }
    void outErrorDb() const { LogAt(LOG_LEVEL_ERROR, "sql.sql", ""); }
    template <typename... Args> void outErrorDb(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_ERROR, "sql.sql", fmt, args...); }
    void outInfo() const { LogAt(LOG_LEVEL_INFO, "server", ""); }
    template <typename... Args> void outInfo(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_INFO, "server", fmt, args...); }
    void outString() const { LogAt(LOG_LEVEL_INFO, "server", ""); }
    template <typename... Args> void outString(char const* fmt, Args const&... args) const { Emit(LOG_LEVEL_INFO, "server", fmt, args...); }

private:
    static void LogAt(LogLevel level, char const* logger, std::string const& message)
    {
        Log::instance()->OutMessage(logger, level, "{}", message);
    }

    // R10 (S4): the level is asked BEFORE the line is formatted. The engine logs a detail line per action per tick per bot (Engine::LogAction,
    // sLog.outDetail), and Format is two snprintf passes plus the string copies; at the shipped Logger.server level those lines are
    // dropped, so formatting them was the whole cost. The arguments are still evaluated by the caller (no change to the engine's own code).
    template <typename... Args>
    static void Emit(LogLevel level, char const* logger, char const* fmt, Args const&... args)
    {
        if (!Log::instance()->ShouldLog(logger, level))
            return;
        LogAt(level, logger, Format(fmt, args...));
    }

    // printf formatting of the old line. A std::string argument reaches %s as its characters: ForeverCore returns
    // std::string where cmangos returned char const*. The copies in the tuple keep them alive for both passes.
    template <typename... Args>
    static std::string Format(char const* fmt, Args const&... args)
    {
        if constexpr (sizeof...(Args) == 0)
            return fmt;
        else
        {
            auto values = std::make_tuple(LogArgument(args)...);
            int len = std::apply([&](auto const&... v) { return std::snprintf(nullptr, 0, fmt, AsCString(v)...); }, values);
            if (len <= 0)
                return fmt;
            std::string out(static_cast<size_t>(len), '\0');
            std::apply([&](auto const&... v) { std::snprintf(out.data(), out.size() + 1, fmt, AsCString(v)...); }, values);
            return out;
        }
    }

    template <typename T>
    static auto LogArgument(T const& value)
    {
        if constexpr (IsString<T>)
            return std::string(value);
        else
            return value;
    }

    template <typename T>
    static auto AsCString(T const& value)
    {
        if constexpr (std::is_same_v<T, std::string>)
            return value.c_str();
        else
            return value;
    }

    template <typename T>
    static constexpr bool IsString = std::is_same_v<std::decay_t<T>, std::string> ||
                                     std::is_same_v<std::decay_t<T>, std::string_view>;
};
#undef sLog
#define sLog (CmangosLogProxy())

// ---------------------------------------------------------------------------------------------------------------
// 5. TOPIC FILES (slice 1, round R3): one file per topic, each included here by one line. TbCompat_Position.h goes last:
//    it ends by making the token `WorldLocation` mean the legacy struct, so nothing after it may name the core's class.
// ---------------------------------------------------------------------------------------------------------------
#include "TbCompat_Config.h"      // Config (ini reader with the Turtle class's interface), ACE_TString
#include "TbCompat_Names.h"       // constants, unit states, member names a macro can carry
#include "TbCompat_Unit.h"        // both-core helpers: line of sight, height, angle, session, respawn point
#include "TbCompat_V.h"           // slice 1, round R4V: values
#include "TbCompat_A.h"           // slice 1, round R4A: actions, triggers, generic strategies, warrior
#include "TbCompat_P.h"           // slice 1, round R4P: the PlayerbotAI class
#include "TbCompat_C.h"           // slice 1, round R4C: engine core, config, log, positions
#include "TbCompat_Unported.h"    // slice 1, round R6A: features that do not work on ForeverCore yet (counted, logged once)
#include "TbCompat_V2.h"          // slice 2, package V2: loot values, corpses, dispel target, the loot object stack
#include "TbCompat_I2.h"          // slice 2, package I2: loot, add loot and use item actions
#include "TbCompat_S3.h"          // slice 3: group fight on orders (threat/tank, pull, orders)
#include "TbCompat_D4.h"          // slice 4, package P4: death and resurrection (dead strategy, release spirit, accept resurrect)
#include "TbCompat_I13.h"          // issue 13: the leave-it-alone list (host/TbIgnore.cpp answers, `.tb ignore` owns it)
#include "TbCompat_S5.h"          // slice 5: the plan loader (world query, field text)
#include "TbCompat_S9.h"          // slice 9, package L9: item loot, group loot rolls (honest votes), the item usage value
#include "TbCompat_W6.h"          // W6a: item weight scales and auto-equip
#include "TbCompat_Quest.h"       // W3: quests (objectives, direct accept/reward/abandon/share, vanilla filter)
#include "TbCompat_Position.h"    // WorldLocation with public mapId/x/y/z/o (must stay last)
