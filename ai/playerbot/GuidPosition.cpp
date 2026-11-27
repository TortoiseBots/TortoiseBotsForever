#include "compat/forever-compat-shim.h"
#include "GuidPosition.h"
#include <numeric>
#include <iomanip>
#include <regex>

#include "GameEventMgr.h"
#include "ObjectAccessor.h"
#include "PlayerbotAI.h"

using namespace ai;
using namespace MaNGOS;

GuidPosition::GuidPosition(std::string qualifier)
{
    std::stringstream b(qualifier);

    char p;
    b >> this->mapId >> p >> this->x >> p >> this->y >> p >> this->z >> p >> this->o;

    //if (b.tellp() == std::streampos(0))
    //    return;

    b >> p;

    uint64 high = 0, low = 0;
    char slash = 0;
    b >> high >> slash >> low;
    ObjectGuid guid;
    if (b && slash == '/')
        guid.SetRawValue(high, low);
    ObjectGuid::operator=(guid);
}

GuidPosition::GuidPosition(CreationMask type, const std::string& qualifier, const WorldPosition& referencePos, uint32 instanceId)
{
    if (type & CreationMask::COORDINATES)
    {
        static const std::regex pattern(
            R"(^\d+;-?\d+(\.\d+)?;-?\d+(\.\d+)?;-?\d+(\.\d+)?;-?\d+(\.\d+)?$)");
        if (std::regex_match(qualifier, pattern))
        {
            WorldPosition::set(WorldPosition(qualifier));
            ObjectGuid::Clear();
            return;
        }
    }

    if (type & CreationMask::GAMETELE)
    {
        GameTele const* tele = sObjectMgr->GetGameTele(qualifier);
        if (tele)
        {
            set(WorldPosition(tele->mapId, tele->position_x, tele->position_y, tele->position_z, referencePos.o));
            ObjectGuid::Clear();
            return;
        }
    }
}

std::string GuidPosition::to_string() const
{
    std::ostringstream b;
    char p = '|';
    b << this->WorldPosition::GetMapId() << p << this->x << p << this->y << p << this->z << p << this->o << p;
    b << ObjectGuid::GetRawValue(1) << '/' << ObjectGuid::GetRawValue(0);
    return b.str();
}

Creature* GuidPosition::GetCreature(uint32 instanceId) const
{
    if (!*this)
        return nullptr;

    if (!getMap(instanceId))
        return nullptr;

    Map* map = getMap(instanceId);
    return IsPet() ? static_cast<Creature*>(map->GetPet(*this)) : map->GetCreature(*this);
}

Unit* GuidPosition::GetUnit(uint32 instanceId) const
{
    if (!*this)
        return nullptr;

    if (IsPlayer())
        return ObjectAccessor::FindPlayer(*this);

    return GetCreature(instanceId);
}

GameObject* GuidPosition::GetGameObject(uint32 instanceId) const
{
    if (!*this)
        return nullptr;

    if (!getMap(instanceId))
        return nullptr;

    return getMap(instanceId)->GetGameObject(*this);
}

Player* GuidPosition::GetPlayer() const
{
    if (!*this)
        return nullptr;

    if (IsPlayer())
        return ObjectAccessor::FindPlayer(*this);

    return nullptr;
}

const FactionTemplateEntry* GuidPosition::GetFactionTemplateEntry() const
{
    if (IsPlayer() && GetPlayer())
        return GetPlayer()->GetFactionTemplateEntry();
    if (IsCreature()  && GetCreatureTemplate())
        return sFactionTemplateStore.LookupEntry(GetCreatureTemplate()->faction);
    if (IsGameObject() && GetGameObjectTemplate())
    {
        GameObjectTemplateAddon const* addon = sObjectMgr->GetGameObjectTemplateAddon(GetGameObjectTemplate()->entry);
        return sFactionTemplateStore.LookupEntry(addon ? addon->Faction : 0);
    }

    return nullptr;
}

const ReputationRank GuidPosition::GetReactionTo(const GuidPosition& other, uint32 instanceId) const
{
    if(other.IsUnit() && other.GetUnit(instanceId))
        if (other.GetUnit(instanceId)->HasUnitFlag(UNIT_FLAG_PLAYER_CONTROLLED))
        {
            if (const Player* unitPlayer = other.GetUnit(instanceId)->GetCharmerOrOwnerPlayerOrPlayerItself())
            {
                if (unitPlayer->HasPlayerFlag(PLAYER_FLAGS_CONTESTED_PVP) && GetFactionTemplateEntry()->IsContestedGuardFaction())
                    return REP_HOSTILE;

                if (const ReputationRank* rank = unitPlayer->GetReputationMgr().GetForcedRankIfAny(GetFactionTemplateEntry()))
                    return (*rank);

                const FactionEntry* unitFactionEntry = sFactionStore.LookupEntry(GetFactionTemplateEntry()->Faction);
                return unitPlayer->GetReputationMgr().IsAtWar(unitFactionEntry) ? REP_HOSTILE : REP_FRIENDLY;
            }
        }

    return PlayerbotAI::GetFactionReaction(GetFactionTemplateEntry(), other.GetFactionTemplateEntry());
}

bool GuidPosition::isDead(uint32 instanceId) const
{
    if (!getMap(instanceId))
        return false;

    if (!getMap(instanceId)->IsGridLoaded(getX(), getY()))
        return false;

    if (IsUnit() && GetUnit(instanceId) && GetUnit(instanceId)->IsInWorld() && GetUnit(instanceId)->IsAlive())
        return false;

    if (IsGameObject() && GetGameObject(instanceId) && GetGameObject(instanceId)->IsInWorld())
        return false;

    return true;
}

uint16 GuidPosition::IsPartOfAPool()
{
    // Spawn pools are read by the core where a spawn record is at hand; this guid carries only the counter, which is not
    // the spawn id on this core.
    return 0;
}

uint16 GuidPosition::GetGameEventId()
{
    return 0;
}

bool GuidPosition::IsEventUnspawned()
{
    return false;
}

std::string GuidPosition::print()
{
    std::ostringstream out;
    out << ObjectGuid::GetRawValue(1) << '/' << ObjectGuid::GetRawValue(0);
    out << ';' << mapId << std::fixed << std::setprecision(2);
    out << ';' << x;
    out << ';' << y;
    out << ';' << z;
    out << ';' << o;

    return out.str();
}