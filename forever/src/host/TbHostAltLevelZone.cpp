// Alt level-zone start move: when one of a player's own alts starts playing on its own (TbHostAltBots.cpp TryStart) and
// stands outside the zone band that fits its level, it is teleported once to a graveyard spot of a zone that fits, so it
// starts questing where it stands less. The Turtle build scattered every alt on every start; this runs only outside the
// band, never below level 10, never in an instance, and never while a real player shares its group.
//
// The spots are a committed data table (forever/data/zones/alt-level-spots.csv, compiled in as
// host/data/TbAltLevelSpots.gen.h), each checked against the core's own safe-loc, map and area stores at startup: the
// module never invents a coordinate and never queries the world database for one. The engine answers the current
// zone's level, the AiPlayerbot.AvoidHostileTowns switch and the guarded-town test through host/TbEngineBrain.h, so this
// file itself reads no legacy header.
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
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"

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
    for (std::size_t i = 0; i < kAltLevelSpotCount; ++i)
    {
        AltLevelSpotRow const& row = kAltLevelSpots[i];
        WorldSafeLocsEntry const* safeLoc = sObjectMgr->GetWorldSafeLoc(row.safeLoc);
        MapEntry const* map = sMapStore.LookupEntry(row.map);
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(row.zone);
        if (!safeLoc || !MatchesSafeLoc(safeLoc->Loc, row) || !map || !map->IsContinent() || map->Instanceable() || !area)
        {
            dropped.push_back(row.safeLoc);
            continue;
        }

        pure::Spot spot;
        spot.safeLoc = row.safeLoc;
        spot.zone = row.zone;
        spot.level = row.level;
        spot.map = row.map;
        spot.x = row.x;
        spot.y = row.y;
        spot.z = row.z;
        spot.homeMask = area->FactionGroupMask;
        if (spot.homeMask == AREATEAM_NONE && area->ParentAreaID)
            if (AreaTableEntry const* parent = sAreaTableStore.LookupEntry(area->ParentAreaID))
                spot.homeMask = parent->FactionGroupMask;
        spot.capital = area->GetFlags().HasFlag(AreaFlags::LinkedChat);
        spot.name = row.zoneName;
        g_spots.push_back(spot);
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

    std::int32_t currentLevel = 0;
    if (!TortoiseBots::engine::TryGetValidatedAreaLevel(bot->GetAreaId() ? bot->GetAreaId() : bot->GetZoneId(), currentLevel))
        currentLevel = 0;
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

    unsigned attempts = 0;
    bool teleportRefused = false;
    for (int const window : {pure::kNearWindow, pure::kWideWindow})
    {
        if (attempts >= pure::kMaxAttempts)
            break;
        std::vector<std::size_t> improving;
        for (std::size_t const index : pure::Candidates(g_spots, botLevel, window, team))
            if (pure::Improves(g_spots[index].level, botLevel, currentLevel, currentCapital))
                improving.push_back(index);
        std::vector<std::size_t> const order = pure::AttemptOrder(g_spots, improving, [](std::size_t count)
        {
            return count ? std::size_t(urand(0, uint32(count - 1))) : std::size_t(0);
        });
        for (std::size_t const index : order)
        {
            if (attempts >= pure::kMaxAttempts)
                break;
            ++attempts;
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
    }

    return Refuse(bot, teleportRefused ? pure::Reason::TeleportFailed : pure::Reason::NoSpot);
}
} // namespace altlevelzone
} // namespace tbhost
