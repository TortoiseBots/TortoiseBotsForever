// Alt level-zone start move: when one of a player's own alts starts playing on its own (TbHostAltBots.cpp TryStart) and
// stands outside the zone band that fits its level, it is teleported once to a graveyard spot of a zone that fits, so it
// starts questing where it stands less. The Turtle build scattered every alt on every start; this runs only outside the
// band, never below level 10, never in an instance, and never while a real player shares its group.
//
// The spots are a committed data table (forever/data/zones/alt-level-spots.csv, compiled in as
// host/data/TbAltLevelSpots.gen.h), each checked at startup against the core's own safe-loc, map and area stores and
// against the terrain data itself: a row is kept only when the core places its point in the zone the row names, and its
// destination level is the world's own zone level, the same answer the start check reads. The module never invents a
// coordinate and never queries the world database for one. The engine answers the current zone's level, the
// AiPlayerbot.AvoidHostileTowns switch and the guarded-town test through host/TbEngineBrain.h, so this file itself reads
// no legacy header.
#include "host/TbHostAltLevelZone.h"

#include "TbBotMgr.h"
#include "host/TbAltLevelZonePure.h"
#include "host/TbEngineBrain.h"
#include "host/data/TbAltLevelSpots.gen.h"

#include "Config.h"
#include "DB2Stores.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Phasing/PhaseShift.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "TerrainMgr.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tbhost
{
namespace altlevelzone
{
namespace
{
bool g_enabled = true;
std::vector<pure::Spot> g_spots;

// The two LinkedChat lookups of the capital test: a capital area, or a bot standing in a capital zone.
bool InCapital(Player* bot)
{
    bool areaLinkedChat = false;
    if (AreaTableEntry const* area = sAreaTableStore.LookupEntry(bot->GetAreaId()))
        areaLinkedChat = area->GetFlags().HasFlag(AreaFlags::LinkedChat);
    bool zoneLinkedChat = false;
    if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId()))
        zoneLinkedChat = zone->GetFlags().HasFlag(AreaFlags::LinkedChat);
    return areaLinkedChat || zoneLinkedChat;
}

bool GroupedWithPlayer(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!member || member == bot || !member->IsInWorld())
            continue;
        if (!TortoiseBots::BotMgr::Instance().IsBot(member->GetGUID()))
            return true;
    }
    return false;
}

// The safe loc must be the core's own point for the row: same map, within a yard.
bool MatchesSafeLoc(WorldLocation const& loc, AltLevelSpotRow const& row)
{
    if (loc.GetMapId() != row.map)
        return false;
    float const dx = loc.GetPositionX() - row.x;
    float const dy = loc.GetPositionY() - row.y;
    float const dz = loc.GetPositionZ() - row.z;
    return dx * dx + dy * dy + dz * dz <= 1.0f;
}

bool Refuse(Player* bot, pure::Reason why)
{
    if (bot)
        TC_LOG_DEBUG("server", "TortoiseBots: alt-bot {} level {} stays: {}", bot->GetName(), bot->GetLevel(),
            pure::ReasonText(why));
    return false;
}

char const* TeamName(pure::Team team)
{
    return team == pure::Team::Alliance ? "Alliance" : "Horde";
}

std::string Levels(std::vector<int> const& levels)
{
    std::string text;
    for (int level : levels)
    {
        if (!text.empty())
            text += ", ";
        text += std::to_string(level);
    }
    return text;
}
} // namespace

void LoadConfig()
{
    g_enabled = sConfigMgr->GetBoolDefault("TortoiseBots.AltBots.LevelZone", true);
}

void BuildIndex()
{
    g_spots.clear();
    std::vector<std::uint32_t> dropped;
    std::size_t otherLevel = 0;
    PhaseShift const phaseShift;   // the creature-load phase: a point's own terrain, no phase overlay
    for (std::size_t i = 0; i < kAltLevelSpotCount; ++i)
    {
        AltLevelSpotRow const& row = kAltLevelSpots[i];
        WorldSafeLocsEntry const* safeLoc = sObjectMgr->GetWorldSafeLoc(row.safeLoc);
        MapEntry const* map = sMapStore.LookupEntry(row.map);
        AreaTableEntry const* zone = sAreaTableStore.LookupEntry(row.zone);
        bool const continent = map && map->IsContinent() && !map->Instanceable();

        // Where the core's own terrain data places the point the alt would land on; the row's zone name is the claim
        // that answer is checked against, so a row whose point lies in a capital or over a border is dropped.
        std::uint32_t placedZone = 0;
        std::uint32_t placedArea = 0;
        bool const pointKnown = safeLoc && continent && zone;
        if (pointKnown)
            sTerrainMgr.GetZoneAndAreaId(phaseShift, placedZone, placedArea, row.map, safeLoc->Loc.GetPositionX(),
                safeLoc->Loc.GetPositionY(), safeLoc->Loc.GetPositionZ());

        // The zone level the world plays by, through the same engine lookup the start check uses; the level compiled
        // into the table is only evidence, since the stored world rows win over the shipped seed.
        std::int32_t level = 0;
        bool const levelKnown = TortoiseBots::engine::TryGetValidatedAreaLevel(row.zone, level) && level > 0;

        pure::Drop const why = pure::WhyDropSpot(safeLoc != nullptr, safeLoc && MatchesSafeLoc(safeLoc->Loc, row),
            map != nullptr, continent, zone != nullptr, placedZone != 0, placedZone, row.zone, levelKnown);
        if (why != pure::Drop::None)
        {
            TC_LOG_DEBUG("server", "TortoiseBots: alt level-zone spot {} (zone {}, map {}) dropped: {}", row.safeLoc,
                row.zone, row.map, pure::DropText(why));
            dropped.push_back(row.safeLoc);
            continue;
        }

        // The area the alt lands in carries the capital and faction answers; the zone it resolves to decides the level.
        AreaTableEntry const* landed = zone;
        if (placedArea != row.zone)
            if (AreaTableEntry const* subArea = sAreaTableStore.LookupEntry(placedArea))
                landed = subArea;

        pure::Spot spot;
        spot.safeLoc = row.safeLoc;
        spot.zone = row.zone;
        spot.level = level;
        spot.map = row.map;
        spot.x = safeLoc->Loc.GetPositionX();
        spot.y = safeLoc->Loc.GetPositionY();
        spot.z = safeLoc->Loc.GetPositionZ();
        spot.homeMask = landed->FactionGroupMask;
        if (spot.homeMask == AREATEAM_NONE && landed->ParentAreaID)
            if (AreaTableEntry const* parent = sAreaTableStore.LookupEntry(landed->ParentAreaID))
                spot.homeMask = parent->FactionGroupMask;
        spot.capital = landed->GetFlags().HasFlag(AreaFlags::LinkedChat);
        spot.name = row.zoneName;
        g_spots.push_back(spot);
        if (level != row.level)
            ++otherLevel;
    }

    if (dropped.empty())
        TC_LOG_INFO("server", "TortoiseBots: alt level-zone spots kept {} of {}", g_spots.size(), kAltLevelSpotCount);
    else
    {
        std::string ids;
        for (std::uint32_t safeLoc : dropped)
        {
            if (!ids.empty())
                ids += " ";
            ids += std::to_string(safeLoc);
        }
        TC_LOG_INFO("server", "TortoiseBots: alt level-zone spots kept {} of {}; dropped: {}", g_spots.size(),
            kAltLevelSpotCount, ids);
    }
    if (otherLevel)
        TC_LOG_INFO("server", "TortoiseBots: alt level-zone: {} of the {} kept spots play at a level other than the "
            "shipped one; the world's value is used", otherLevel, g_spots.size());

    for (pure::Team const team : {pure::Team::Alliance, pure::Team::Horde})
    {
        std::vector<int> const uncovered = pure::UncoveredLevels(g_spots, team);
        if (!uncovered.empty())
            TC_LOG_WARN("server", "TortoiseBots: alt level-zone: no spot for {} levels {}", TeamName(team),
                Levels(uncovered));
    }
}

bool TryMove(Player* bot)
{
    if (!g_enabled)
        return Refuse(bot, pure::Reason::Disabled);
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
        return Refuse(bot, pure::Reason::Teleporting);
    if (!bot->IsAlive())
        return Refuse(bot, pure::Reason::Dead);
    if (bot->IsInCombat())
        return Refuse(bot, pure::Reason::InCombat);
    if (bot->IsInFlight())
        return Refuse(bot, pure::Reason::InFlight);
    Map* map = bot->GetMap();
    if (!map || map->Instanceable())
        return Refuse(bot, pure::Reason::Instance);
    std::int32_t const botLevel = bot->GetLevel();
    if (botLevel < pure::kMinBotLevel)
        return Refuse(bot, pure::Reason::BelowMinLevel);
    if (GroupedWithPlayer(bot))
        return Refuse(bot, pure::Reason::GroupedWithPlayer);

    // The whole zone's average level, the same metric the destination table scores: a town inside a fitting zone can
    // rate below it, and reading the subarea would move an alt out of a zone that already fits. An unknown zone stays.
    std::int32_t currentLevel = 0;
    if (std::uint32_t const zoneId = bot->GetZoneId())
        TortoiseBots::engine::TryGetValidatedAreaLevel(zoneId, currentLevel);
    bool const currentCapital = InCapital(bot);
    pure::Skip const skip = pure::WhySkip(botLevel, currentLevel, currentCapital);
    if (skip == pure::Skip::BelowMinLevel)
        return Refuse(bot, pure::Reason::BelowMinLevel);
    if (skip == pure::Skip::UnknownZoneLevel)
        return Refuse(bot, pure::Reason::UnknownZoneLevel);
    if (skip == pure::Skip::InBand)
        return Refuse(bot, pure::Reason::InBand);

    pure::Team team;
    if (bot->GetTeam() == ALLIANCE)
        team = pure::Team::Alliance;
    else if (bot->GetTeam() == HORDE)
        team = pure::Team::Horde;
    else
        return Refuse(bot, pure::Reason::NoSpot);

    std::vector<char> inNear(g_spots.size(), 0);
    std::vector<std::size_t> near;
    for (std::size_t const index : pure::Candidates(g_spots, botLevel, pure::kNearWindow, team))
        if (pure::Improves(g_spots[index].level, botLevel, currentLevel, currentCapital))
        {
            near.push_back(index);
            inNear[index] = 1;
        }
    std::vector<std::size_t> wide;
    for (std::size_t const index : pure::Candidates(g_spots, botLevel, pure::kWideWindow, team))
        if (!inNear[index] && pure::Improves(g_spots[index].level, botLevel, currentLevel, currentCapital))
            wide.push_back(index);

    bool teleportRefused = false;
    std::vector<std::size_t> const plan = pure::AttemptPlan(g_spots, near, wide, [](std::size_t count)
    {
        return count ? std::size_t(urand(0, uint32(count - 1))) : std::size_t(0);
    });
    for (std::size_t const index : plan)
    {
        pure::Spot const& spot = g_spots[index];
        if (TortoiseBots::engine::AvoidHostileTowns() &&
            TortoiseBots::engine::IsGuardedHostileTownFor(bot, spot.map, spot.x, spot.y, spot.z, pure::kGuardRadiusYd))
            continue;
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        if (!bot->TeleportTo(WorldLocation(spot.map, spot.x, spot.y, spot.z, bot->GetOrientation()), TELE_TO_NOT_UNSUMMON_PET))
        {
            teleportRefused = true;
            continue;
        }
        TC_LOG_INFO("server", "TortoiseBots: alt-bot {} level {} moved to {} (zone {}, level {}, safe loc {})",
            bot->GetName(), botLevel, spot.name, spot.zone, spot.level, spot.safeLoc);
        return true;
    }

    return Refuse(bot, teleportRefused ? pure::Reason::TeleportFailed : pure::Reason::NoSpot);
}
} // namespace altlevelzone
} // namespace tbhost
