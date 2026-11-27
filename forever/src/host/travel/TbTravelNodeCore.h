#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "DatabaseEnv.h"

#include "MMapManager.h"   // MMAP::MMapManager: the navmesh and per-tile probe of the generator
#include "Maps/TerrainMgr.h"
#include "DB2Stores.h"
#include "host/TbWorldQueryHelpers.h"   // WorldQueryCompat: the single-table SELECT guard (backticked table and column names)
#include "host/TbQuestLogHelpers.h"   // LegacyFormatW3: printf formatting for the node store's INSERT/UPDATE statements

#include "host/TbHostTaxi.h"
#include "host/TbHostTransport.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/travel/CreatureLevelPolicy.h"
#include "playerbot/policy/travel/TaxiChoicePolicy.h"
#include "playerbot/policy/travel/TravelGraphGenPolicy.h"
#include "playerbot/policy/travel/TravelGraphPolicy.h"

class PlayerbotAI;

#ifndef SIZEFMTD
#define SIZEFMTD "%zu"
#endif

// The travel graph's node store (its schema guard and save transaction), the generator's navmesh access, and the flight and
// transport legs the route executors board through the W5 host seams.
namespace tbhost
{
namespace travel
{

// A read of ai_playerbot_travelnode, _link or _path. The guard asks information_schema whether the table and every column
// the query names exist: ForeverCore's connection aborts the server on a missing table or column, and a missing table reads
// as "no rows" here, which is what the loader already handles: the travel graph stays empty and travel does nothing.
inline QueryResult NodeQuery(char const* sql, bool* schemaMissing = nullptr)
{
    return WorldQueryCompat(sql, schemaMissing);
}

// A server set up without the module's SQL has no travel tables, so the first-start generation could never save its graph.
// When generation is on, the loader creates the three empty tables first (the same statements forever/sql/world ships).
inline void EnsureNodeTables()
{
    static char const* const statements[] = {
        "CREATE TABLE IF NOT EXISTS `ai_playerbot_travelnode` ( `id` mediumint unsigned NOT NULL, `name` varchar(1024) NOT NULL, `map_id` mediumint unsigned NOT NULL, `x` float NOT NULL, `y` float NOT NULL, `z` float NOT NULL, `linked` tinyint unsigned NOT NULL DEFAULT 0, PRIMARY KEY (`id`) ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb3;",
        "CREATE TABLE IF NOT EXISTS `ai_playerbot_travelnode_link` ( `node_id` mediumint unsigned NOT NULL, `to_node_id` mediumint unsigned NOT NULL, `type` tinyint unsigned NOT NULL DEFAULT 0, `object` bigint unsigned NOT NULL DEFAULT 0, `distance` float NOT NULL DEFAULT 0, `swim_distance` float NOT NULL DEFAULT 0, `extra_cost` float NOT NULL DEFAULT 0, `calculated` tinyint unsigned NOT NULL DEFAULT 0, `max_creature_0` tinyint unsigned NOT NULL DEFAULT 0, `max_creature_1` tinyint unsigned NOT NULL DEFAULT 0, `max_creature_2` tinyint unsigned NOT NULL DEFAULT 0, PRIMARY KEY (`node_id`, `to_node_id`) ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb3;",
        "CREATE TABLE IF NOT EXISTS `ai_playerbot_travelnode_path` ( `node_id` mediumint unsigned NOT NULL, `to_node_id` mediumint unsigned NOT NULL, `nr` mediumint unsigned NOT NULL, `map_id` mediumint unsigned NOT NULL, `x` float NOT NULL, `y` float NOT NULL, `z` float NOT NULL, PRIMARY KEY (`node_id`, `to_node_id`, `nr`) ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb3;",
    };
    for (char const* statement : statements)
        WorldDatabase.DirectExecute(statement);
}

// Are the three travel-node tables, with every column the saver writes, there? Asked once before the first write: a statement
// naming a missing table or column aborts ForeverCore (the same rule the read guard follows), so the save is skipped with one
// line instead (does less; the graph in memory is unaffected).
inline bool NodeStoreWritable()
{
    return WorldSchemaHasCompat("ai_playerbot_travelnode", { "id", "name", "map_id", "x", "y", "z", "linked" }) &&
        WorldSchemaHasCompat("ai_playerbot_travelnode_link",
            { "node_id", "to_node_id", "type", "object", "distance", "swim_distance", "extra_cost", "calculated",
              "max_creature_0", "max_creature_1", "max_creature_2" }) &&
        WorldSchemaHasCompat("ai_playerbot_travelnode_path", { "node_id", "to_node_id", "nr", "map_id", "x", "y", "z" });
}

// The saver's one transaction. The save writes a whole graph (hundreds of thousands of path rows): as autocommit statements that
// is an hour-class stall on the world thread, and a crash between the DELETEs and the last INSERT leaves empty tables. So the
// DELETEs and every INSERT are appended to one transaction that commits on the calling thread when the saver is done.
inline WorldDatabaseTransaction& NodeTransaction()
{
    static WorldDatabaseTransaction transaction;
    return transaction;
}

inline void DbBegin()
{
    NodeTransaction() = WorldDatabase.BeginTransaction();
}

inline void DbCommit()
{
    WorldDatabaseTransaction& transaction = NodeTransaction();
    if (!transaction)
        return;

    WorldDatabase.DirectCommitTransaction(transaction);
    transaction.reset();
}

// One write of the saver (after NodeStoreWritable): printf formats sent as text, because ForeverCore's PExecute takes `{}`
// formats and would silently drop the arguments. Inside the saver's transaction it is appended to it; outside one it is a
// DirectExecute on the calling thread.
template <class... Args>
inline void NodeExecute(char const* format, Args... args)
{
    std::string const sql = LegacyFormatW3(format, args...);
    WorldDatabaseTransaction& transaction = NodeTransaction();
    if (transaction)
        transaction->Append(sql.c_str());
    else
        WorldDatabase.DirectExecute(sql.c_str());
}

// Load the map data under one grid of a map, the way the core loads it when an object is added to that grid
// (Map::EnsureGridCreated: TerrainInfo::LoadMapAndVMap + LoadMMap). ForeverCore loads it per instance id.
inline bool MmapTileLoad(uint32 mapId, uint32 instanceId, int x, int y)
{
    std::shared_ptr<TerrainInfo> terrain = TerrainMgr::Instance().LoadTerrain(mapId);
    if (!terrain)
        return false;

    terrain->LoadMapAndVMap(x, y);
    terrain->LoadMMap(instanceId, x, y);
    return true;
}

// A stored flight link may carry this bot only when it knows both ends and can pay the fare: the from node (the bot boards
// there), the faction of each end (the mount a team can use) and the classic maps feed the pure per-link decision; the fare
// is the path's own price. A refused link costs -1 and the A* routes around it.
inline bool FlightLinkUsable(Player* bot, TaxiPathEntry const* taxiPath, uint32 cGold)
{
    if (!bot || !taxiPath)
        return false;
    uint32 const fromId = taxiPath->FromTaxiNode;
    uint32 const toId = taxiPath->ToTaxiNode;
    TaxiNodesEntry const* fromNode = sTaxiNodesStore.LookupEntry(fromId);
    TaxiNodesEntry const* toNode = sTaxiNodesStore.LookupEntry(toId);
    bool const cheater = bot->isTaxiCheater();
    uint32 const teamIdx = bot->GetTeam() == ALLIANCE ? 1 : 0;
    ai::FlightLinkAccess access;
    access.fromKnown = cheater || bot->m_taxi.IsTaximaskNodeKnown(fromId);
    access.toKnown = cheater || bot->m_taxi.IsTaximaskNodeKnown(toId);
    access.fareCopper = taxiPath->Cost;
    access.botMoneyCopper = cGold;
    access.fromFactionOk = fromNode && fromNode->MountCreatureID[teamIdx] != 0;
    access.toFactionOk = toNode && toNode->MountCreatureID[teamIdx] != 0;
    access.fromClassic = fromNode && ai::IsClassicContinentMap(fromNode->ContinentID);
    access.toClassic = toNode && ai::IsClassicContinentMap(toNode->ContinentID);
    return ai::DecideFlightLinkUsable(access).action == ai::TaxiChoiceResult::Fly;
}

// Boards a graph flight leg through the W5 host seam: learn the master's node when it is new, then fly the core's own
// ActivateTaxi path. Never instant flight or teleport: the bot flies for real and TickLandingWatch logs the landing. Always
// handled here, so no legacy body runs. False is the refusal (unknown node, fare, the master out of reach).
inline bool TaxiFly(PlayerbotAI* ai, uint32 pathId, bool* handled)
{
    if (handled)
        *handled = true;
    Player* bot = ai ? ai->GetBot() : nullptr;
    TaxiPathEntry const* taxiPath = bot ? sTaxiPathStore.LookupEntry(pathId) : nullptr;
    if (!taxiPath)
        return false;
    Creature* npc = tbhost::taxi::NearestFlightMaster(bot);
    if (!npc)
        return false;
    uint32 const nodeId = tbhost::taxi::NodeOfFlightMaster(bot, npc);
    if (nodeId && !bot->isTaxiCheater() && !bot->m_taxi.IsTaximaskNodeKnown(nodeId))
        tbhost::taxi::Learn(bot, npc);
    std::string fail;
    return tbhost::taxi::Fly(bot, npc, taxiPath->ToTaxiNode, &fail);
}

// Arms a graph transport leg through the W5 host seam: the engine tick boards the stopped transport where it stands, rides it
// and leaves at the destination dock. Always returns false: the bot waits at the dock while TickRide works, so no call site
// may read this as boarded. A refused StartRide is the host's own [W5] ride-refused line; the bot keeps waiting.
inline bool RideBoard(PlayerbotAI* ai, uint32 entry, bool* handled)
{
    if (handled)
        *handled = true;
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !entry || tbhost::ride::IsOnBoard(bot))
        return false;
    std::string fail;
    tbhost::ride::StartRide(bot, entry, &fail);
    return false;
}

// One map's navmesh for the generator's own Detour queries, held under the navmesh read lock: no tile load or unload can
// change the mesh while a query runs, and the query is the calling thread's own (the query MMapManager hands out per
// instance is shared and not thread-safe). GetNavMesh answers null until the map's mesh data exists, which the caller's
// tile load creates.
class GenNavMesh
{
public:
    GenNavMesh(uint32 mapId, uint32 instanceId)
    {
        MMAP::MMapManager* mmap = MMAP::MMapManager::instance();
        _mesh = mmap ? mmap->GetNavMesh(mapId, instanceId) : nullptr;
        _ready = _mesh && dtStatusSucceed(_query.init(_mesh, kMaxNodes));
    }

    bool Ready() const { return _ready; }
    dtNavMesh* Mesh() const { return _mesh; }
    dtNavMeshQuery const* Query() const { return &_query; }

private:
    // The core's own instance query node pool (MMapManager.cpp:39: long bot routes ran out at 1024).
    static constexpr int kMaxNodes = 8192;
    // The documented pattern for a search off a map-update thread: the thread flag, then the shared tile lock for the whole search.
    MMAP::ScopedThreadNavMeshQuery _threadQuery;
    MMAP::NavMeshReadLock _lock;
    dtNavMesh* _mesh = nullptr;
    dtNavMeshQuery _query;
    bool _ready = false;
};

// Is the navmesh tile of this grid loaded? The mesh existing is not enough: a Detour query over a missing tile finds no
// polygon. Detour reads the world point as (y, z, x) into its own tile space; calcTileLoc answers indices relative to the
// map's navmesh origin (Stormwind is tile (13, 13), not world grid (48, 32)), so getTileAt on those indices is the whole
// check. Only the world grid indices the caller passes are bounded.
inline bool NavMeshTileLoaded(uint32 mapId, uint32 instanceId, int gridX, int gridY,
    float pointX, float pointY, float pointZ)
{
    if (!ai::TravelGenGridInBounds(gridX, gridY, MAX_NUMBER_OF_GRIDS))
        return false;

    MMAP::ScopedThreadNavMeshQuery threadQuery;
    MMAP::NavMeshReadLock lock;
    MMAP::MMapManager* mmap = MMAP::MMapManager::instance();
    dtNavMesh* navMesh = mmap ? mmap->GetNavMesh(mapId, instanceId) : nullptr;
    if (!navMesh)
        return false;

    float const point[3] = { pointY, pointZ, pointX };
    int tx = 0, ty = 0;
    navMesh->calcTileLoc(point, &tx, &ty);
    return navMesh->getTileAt(tx, ty, 0) != nullptr;
}

} // namespace travel
} // namespace tbhost
