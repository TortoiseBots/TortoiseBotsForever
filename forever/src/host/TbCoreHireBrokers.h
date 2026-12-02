// ForeverCore 0.1.40 spawns PlayerbotV2's sellsword brokers on the spots our <Mercenary Hire> recruiters stand on.
//
// The module's world migration that deletes those spawn rows (forever/sql/world/2026_12_01_00_...) is recorded on a
// 0.1.39.1 database, where it removes no row; the updater runs a file again only when its text changes
// (UpdateFetcher.cpp), and the module's directory is outside the fork's later-custom-file replay chain, so after the
// move to 0.1.40 the core's file inserts the brokers and our recorded migration is skipped. This pass runs at world
// start, after the core's database update whichever order the two updaters ran in, and deletes the same exact
// (spawn, entry) rows: a row has to still hold the broker's entry, so a spawn whose guid was reused for another
// creature stays. The row also goes from the loaded spawn store, or this run's maps would still spawn it from memory.
#pragma once

#include "Define.h"
#include "ObjectMgr.h"

#include "host/TbSqlNames.h"
#include "host/TbWorldWrite.h"

#include <string>

namespace TortoiseBots
{
namespace corecompat
{
struct CoreHireBrokerSpawn
{
    uint32 spawnId;
    uint32 entry;
};

// The rows of the core's 2026_10_31_20_world_forever_hire_brokers.sql: 30 sellsword captains, six veteran
// recruiters and three black-market brokers. Spawn 61100039 (Westfall) and 61100099 are not broker spawns on a
// recruiter's spot and are not listed.
inline constexpr CoreHireBrokerSpawn kCoreHireBrokerSpawns[] = {
    { 61100000, 6110000 },
    { 61100001, 6110001 },
    { 61100002, 6110002 },
    { 61100003, 6110003 },
    { 61100004, 6110004 },
    { 61100005, 6110005 },
    { 61100006, 6110006 },
    { 61100007, 6110007 },
    { 61100008, 6110008 },
    { 61100009, 6110009 },
    { 61100010, 6110010 },
    { 61100011, 6110011 },
    { 61100012, 6110012 },
    { 61100013, 6110013 },
    { 61100014, 6110014 },
    { 61100015, 6110015 },
    { 61100016, 6110016 },
    { 61100017, 6110017 },
    { 61100018, 6110018 },
    { 61100019, 6110019 },
    { 61100020, 6110020 },
    { 61100021, 6110021 },
    { 61100022, 6110022 },
    { 61100023, 6110023 },
    { 61100024, 6110024 },
    { 61100025, 6110025 },
    { 61100026, 6110026 },
    { 61100027, 6110027 },
    { 61100028, 6110028 },
    { 61100029, 6110029 },
    { 61100030, 6110100 },
    { 61100031, 6110101 },
    { 61100032, 6110102 },
    { 61100033, 6110103 },
    { 61100034, 6110104 },
    { 61100035, 6110105 },
    { 61100036, 6110200 },
    { 61100037, 6110201 },
    { 61100038, 6110202 },
};

// What one world-start pass did. `loaded` is the guarantee for this run: those spawns left the loaded store, so no
// map places them. `stored` counts the rows the world table held; `submitted` says the guarded delete of exactly those
// rows was accepted (the write lands on the database threads, so the next start's pass repeats it if it was lost).
struct HireBrokerCleanup
{
    uint32 loaded = 0;
    uint32 stored = 0;
    bool submitted = true;
};

// Deletes every listed row the world still holds under the same entry, and drops it from the loaded spawn store.
// A server that never saw the brokers (a 0.1.39.1 install whose modules did not move, or any start after the first
// pass) gets zeroes and no write.
inline HireBrokerCleanup RemoveCoreHireBrokers()
{
    std::string pairs;
    for (CoreHireBrokerSpawn const& spawn : kCoreHireBrokerSpawns)
    {
        if (!pairs.empty())
            pairs += ',';
        pairs += '(' + std::to_string(spawn.spawnId) + ',' + std::to_string(spawn.entry) + ')';
    }

    std::string const condition = " WHERE (`guid`, `id`) IN (" + pairs + ')';
    QueryResult rows = TbSqlNames::Query(("SELECT `guid`, `id` FROM `creature`" + condition).c_str());
    if (!rows)
        return {};

    HireBrokerCleanup cleanup;
    do
    {
        Field* fields = rows->Fetch();
        uint32 const spawnId = fields[0].GetUInt32();
        uint32 const entry = fields[1].GetUInt32();
        if (CreatureData const* data = sObjectMgr->GetCreatureData(spawnId))
        {
            if (data->id == entry)
            {
                sObjectMgr->DeleteCreatureData(spawnId);
                ++cleanup.loaded;
            }
        }
        ++cleanup.stored;
    } while (rows->NextRow());

    if (cleanup.stored)
        cleanup.submitted = TbSqlNames::ExecuteIfSchema("creature", { "guid", "id" }, "DELETE FROM `creature`" + condition);
    return cleanup;
}
} // namespace corecompat
} // namespace TortoiseBots
