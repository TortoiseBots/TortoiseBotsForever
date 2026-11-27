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

#include "Common.h"
#include "Define.h"
#include "SharedDefines.h"
#include "AuctionHouseMgr.h"
#include "Bag.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "Cell.h"
#include "CellImpl.h"
#include "ChannelMgr.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "Corpse.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DB2Stores.h"
#include "DB2Structure.h"
#include "DBCEnums.h"
#include "DatabaseEnv.h"
#include "DynamicObject.h"
#include "Formulas.h"
#include "GameEventMgr.h"
#include "GameObject.h"
#include "GameTime.h"
#include "GossipDef.h"
#include "GridDefines.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "InstanceScript.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "LFGMgr.h"
#include "Log.h"
#include "Loot.h"
#include "LootMgr.h"
#include "Mail.h"
#include "Map.h"
#include "MapManager.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "Object.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "PathGenerator.h"
#include "Pet.h"
#include "PhasingHandler.h"
#include "Player.h"
#include "QuestDef.h"
#include "RBAC.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraDefines.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellDefines.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TerrainMgr.h"
#include "ThreatManager.h"
#include "Timer.h"
#include "Totem.h"
#include "Transport.h"
#include "Unit.h"
#include "Util.h"
#include "VMapFactory.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <numeric>
#include <queue>
#include <stack>
#include <tuple>

// ---------------------------------------------------------------------------------------------------------------
// 1. TYPE NAMES
// ---------------------------------------------------------------------------------------------------------------
// (`Config`, the per-file ini reader, is our own class: TbCompat_Config.h, included at the end of this file.)

// The classic client's three spell-effect slots (DBCEnums.h:153-163 on the Turtle core): the bot's effect loops and
// masks read the first three effects of the core's effect vector.
#define MAX_EFFECT_INDEX 3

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

// sLog: cmangos logged with printf formats through `sLog.outX(...)`. ForeverCore logs through `sLog->OutMessage`
// with a named logger and std::format placeholders: "server" is the server log and "sql.sql" the DB-error log, the
// two files cmangos wrote those levels to. The proxy formats the old line here and hands it to the core logger as
// one argument, so sink, text and severity stay the same. Level: cmangos basic/string/info -> INFO, detail/debug
// -> DEBUG (both hidden at the shipped Logger.server=3, as cmangos's log level 2/3 is), error -> ERROR.
struct CmangosLogProxy
{
    operator Log*() const { return Log::instance(); }
    Log* operator->() const { return Log::instance(); }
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
// 5. TOPIC FILES (slice 1, round R3): one file per topic, each included here by one line.
// ---------------------------------------------------------------------------------------------------------------
#include "host/TbLegacyConfig.h"      // Config (ini reader with the Turtle class's interface), ACE_TString
#include "host/TbCoreNames.h"       // constants, unit states, member names a macro can carry
#include "host/TbUnitHelpers.h"        // both-core helpers: line of sight, height, angle, session, respawn point
#include "host/TbValueHelpers.h"           // slice 1, round R4V: values
#include "host/TbActionHelpers.h"           // slice 1, round R4A: actions, triggers, generic strategies, warrior
#include "host/TbAiHelpers.h"           // slice 1, round R4P: the PlayerbotAI class
#include "host/TbEngineGlue.h"           // slice 1, round R4C: engine core, config, log, positions
#include "host/TbUnported.h"    // slice 1, round R6A: features that do not work on ForeverCore yet (counted, logged once)
#include "host/TbLootValueHelpers.h"          // slice 2, package V2: loot values, corpses, dispel target, the loot object stack
#include "host/TbLootActionHelpers.h"          // slice 2, package I2: loot, add loot and use item actions
#include "host/TbGroupOrderHelpers.h"          // slice 3: group fight on orders (threat/tank, pull, orders)
#include "host/TbDeathHelpers.h"          // slice 4, package P4: death and resurrection (dead strategy, release spirit, accept resurrect)
#include "host/TbIgnoreHelpers.h"          // issue 13: the leave-it-alone list (host/TbIgnore.cpp answers, `.tb ignore` owns it)
#include "host/TbWorldQueryHelpers.h"          // slice 5: the plan loader (world query, field text)
#include "host/TbLootRollHelpers.h"          // slice 9, package L9: item loot, group loot rolls (honest votes), the item usage value
#include "host/TbEquipHelpers.h"          // W6a: item weight scales and auto-equip
#include "host/TbQuestActionHelpers.h"       // W3: quests (objectives, direct accept/reward/abandon/share, vanilla filter)
