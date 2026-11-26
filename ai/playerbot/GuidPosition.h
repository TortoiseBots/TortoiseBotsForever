#pragma once
#include "WorldPosition.h"

namespace ai
{
    // A guid-shaped record of (kind, template entry, number): it names no live object.
    inline ObjectGuid GuidFromNumbers(HighGuid hi, uint32 entry, uint32 counter)
    {
        if (!counter)
            return ObjectGuid::Empty;
        switch (hi)
        {
            case HighGuid::Player:
                return ObjectGuid::Create<HighGuid::Player>(counter);
            case HighGuid::Item:
                return ObjectGuid::Create<HighGuid::Item>(counter);
            default:
                return ObjectGuidFactory::CreateWorldObject(hi, 0, 0, 0, 0, entry, counter);
        }
    }

    class GuidPosition : public ObjectGuid, public WorldPosition
    {
    public:
        GuidPosition() : ObjectGuid(), WorldPosition() {}
        GuidPosition(ObjectGuid guid, WorldPosition pos) : ObjectGuid(guid), WorldPosition(pos) {};
        GuidPosition(ObjectGuid guid, const uint32 mapId, const uint32 instanceId) : ObjectGuid(guid) { WorldPosition::set(guid, mapId, instanceId); if (getX() == 0 && getY() == 0 && getZ() == 0) ObjectGuid::Clear(); }
        GuidPosition(ObjectGuid guid, const WorldObject* wo) : ObjectGuid(guid), WorldPosition(wo) {}
        // A legacy raw id has no 128-bit form; only 0 (the empty guid) is meaningful here.
        GuidPosition(uint64 const& /*guid*/, WorldPosition const& pos) : ObjectGuid(), WorldPosition(pos) {};
        GuidPosition(std::pair<ObjectGuid::LowType const, CreatureData> const* dataPair)
            : ObjectGuid(dataPair ? ObjectGuid::Create<HighGuid::Creature>(uint16(dataPair->second.mapId), dataPair->second.id, dataPair->first) : ObjectGuid()), WorldPosition(dataPair) {};
        // The game object form has no guid on this core: its spawn counter is not the guid counter.
        GuidPosition(std::pair<ObjectGuid::LowType const, GameObjectData> const* dataPair) : ObjectGuid(), WorldPosition(dataPair) {};
        GuidPosition(const WorldObject* wo) : WorldPosition(wo) { ObjectGuid::operator=(wo->GetGUID()); };
        GuidPosition(HighGuid hi, uint32 entry, uint32 counter = 1, WorldPosition pos = WorldPosition()) : ObjectGuid(GuidFromNumbers(hi, entry, counter)), WorldPosition(pos) {};
        GuidPosition(std::string qualifier);

        enum CreationMask
        {
            NONE = 0,
            COORDINATES = 1 << 0,
            GAMETELE = 1 << 1,
            CREATURE_GUID = 1 << 2,
            OBJECT_GUID = 1 << 3,
            UNKNOWN = (COORDINATES | GAMETELE | CREATURE_GUID | OBJECT_GUID)
        };

        GuidPosition(CreationMask type, const std::string& qualifier, const WorldPosition& referencePos = WorldPosition(), uint32 instanceId = 0);

        virtual std::string to_string() const override;

        // Penqle's sObjectMgr.GetCreatureData returns const CreatureData*.
        CreatureData const* GetCreatureData() const { return IsCreature() ? sObjectMgr->GetCreatureData(GetCounter()) : nullptr; }
        CreatureTemplate const* GetCreatureTemplate() const { return IsCreature() ? sObjectMgr->GetCreatureTemplate(GetEntry()) : nullptr; };

        GameObjectData const* GetGameObjectData() const { return IsGameObject() ? sObjectMgr->GetGameObjectData(GetCounter()) : nullptr; }
        GameObjectTemplate const* GetGameObjectTemplate() const { return IsGameObject() ? sObjectMgr->GetGameObjectTemplate(GetEntry()) : nullptr; };

        WorldObject* GetWorldObject(uint32 m_instanceId) const
        {
            Map* map = getMap(m_instanceId);
            if (!map)
                return nullptr;
            switch (GetHigh())
            {
                case HighGuid::Creature:
                case HighGuid::Vehicle:
                    return map->GetCreature(*this);
                case HighGuid::GameObject:
                    return map->GetGameObject(*this);
                case HighGuid::Pet:
                    return map->GetPet(*this);
                case HighGuid::DynamicObject:
                    return map->GetDynamicObject(*this);
                case HighGuid::Corpse:
                    return map->GetCorpse(*this);
                case HighGuid::Player:
                    return ObjectAccessor::GetPlayer(map, *this);
                default:
                    return nullptr;
            }
        }
        Creature* GetCreature(uint32 instanceId) const;
        Unit* GetUnit(uint32 instanceId) const;
        GameObject* GetGameObject(uint32 instanceId) const;
        Player* GetPlayer() const;


        void updatePosition(uint32 m_instanceId) { WorldObject* wo = GetWorldObject(m_instanceId); if (wo) WorldPosition::set(wo); }

        // Penqle's CreatureInfo has npc_flags (lowercase + underscore); cmangos has npc_flags.
        bool HasNpcFlag(NPCFlags flag) { return IsCreature() && GetCreatureTemplate()->npcflag & flag; }
        bool isGoType(GameobjectTypes type) { return IsGameObject() && GetGameObjectTemplate()->type == type; }

        const FactionTemplateEntry* GetFactionTemplateEntry() const;
        const ReputationRank GetReactionTo(const GuidPosition& other, uint32 instanceId) const;
        bool IsFriendlyTo(const GuidPosition& other, const uint32 instanceId) { return (GetFactionTemplateEntry() && other.GetFactionTemplateEntry()) ? (GetReactionTo(other, instanceId) > REP_NEUTRAL) : false; }
        bool IsHostileTo(const GuidPosition& other, const uint32 instanceId) const { return (GetFactionTemplateEntry() && other.GetFactionTemplateEntry()) ? (GetReactionTo(other, instanceId) < REP_NEUTRAL) : false; }

        const ReputationRank GetReactionTo(WorldObject* object) { return GetReactionTo(GuidPosition(object), object->GetInstanceId()); }
        bool IsFriendlyTo(WorldObject* object) { return IsFriendlyTo(GuidPosition(object), object->GetInstanceId()); }
        bool IsHostileTo(const WorldObject* object) { return IsHostileTo(GuidPosition(object), object->GetInstanceId()); }

        bool isDead(uint32 instanceId) const; //For loaded grids check if the unit/object is unloaded/dead.

        uint16 IsPartOfAPool();
        uint16 GetGameEventId();
        bool IsEventUnspawned();

        virtual std::string print();

        // GuidPosition diamond-inherits ObjectGuid::IsEmpty AND WorldLocation::IsEmpty.
        // Bot intent here is to check the ObjectGuid is empty (not the WorldLocation), so qualify explicitly.
        operator bool() const { return getX() != 0 || getY() != 0 || getZ() != 0 || !ObjectGuid::IsEmpty(); }
        bool operator!() const { return getX() == 0 && getY() == 0 && getZ() == 0 && ObjectGuid::IsEmpty(); }
        bool operator== (ObjectGuid const& guid) const { return static_cast<ObjectGuid const&>(*this) == guid; }
        bool operator!= (ObjectGuid const& guid) const { return static_cast<ObjectGuid const&>(*this) != guid; }
        bool operator< (ObjectGuid const& guid) const { return static_cast<ObjectGuid const&>(*this) < guid; }
    };

    inline ByteBuffer& operator<<(ByteBuffer& b, GuidPosition& guidP)
    {
        // The guid+position wire form is not ported: nothing is written.
        return b;
    }

    inline ByteBuffer& operator>>(ByteBuffer& b, GuidPosition& g)
    {
        ObjectGuid guid;
        WorldPosition pos;

        b >> guid;
        b >> pos;

        g = GuidPosition(guid, pos);

        return b;
    }

    class AsyncGuidPosition : public GuidPosition
    {
    public:
        AsyncGuidPosition() : GuidPosition() {}
        AsyncGuidPosition(GuidPosition guidP) : GuidPosition(guidP) {};
        virtual void setAreaFlag(int16 flag) { areaFlag = flag; }
        virtual void FetchArea() { areaFlag = WorldPosition::getAreaFlag(); }
        virtual uint16 getAreaFlag() const override { return areaFlag.has_value() ? areaFlag.value() : WorldPosition::getAreaFlag(); }
    private:
        std::optional<int16> areaFlag;
    };
}