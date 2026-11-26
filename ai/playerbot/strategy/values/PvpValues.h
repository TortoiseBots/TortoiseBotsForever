#pragma once
#include "playerbot/PlayerbotAI.h"

#include "playerbot/strategy/Value.h"
#include "playerbot/strategy/AiObjectContext.h"

namespace ai
{
    class BgTypeValue : public ManualSetValue<uint32>
    {
    public:
        BgTypeValue(PlayerbotAI* ai) : ManualSetValue<uint32>(ai, 0, "bg type") {}
    };

    class BgRoleValue : public ManualSetValue<uint32>
    {
    public:
        BgRoleValue(PlayerbotAI* ai) : ManualSetValue<uint32>(ai, 0, "bg role") {}
    };

    // AiPlayerbot.WsgFlagRoles cache: hash of the instance id and the
    // team's member GUIDs, low two bits cleared, | (role + 1); 0 = not
    // assigned yet.
    class WsgFlagRoleValue : public ManualSetValue<uint32>
    {
    public:
        WsgFlagRoleValue(PlayerbotAI* ai) : ManualSetValue<uint32>(ai, 0, "wsg flag role") {}
    };

    class BgMastersValue : public SingleCalculatedValue<std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*>>, public Qualified
    {
    public:
        BgMastersValue(PlayerbotAI* ai) : SingleCalculatedValue<std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*>>(ai, "bg masters"), Qualified() {}
        virtual std::list<std::pair<ObjectGuid::LowType const, CreatureData> const*> Calculate() override;
    };

    class BgMasterValue : public CDPairCalculatedValue, public Qualified
    {
    public:
        BgMasterValue(PlayerbotAI* ai) : CDPairCalculatedValue(ai, "bg master", 60), Qualified() {}
        virtual std::pair<ObjectGuid::LowType const, CreatureData> const* Calculate() override;
        virtual std::pair<ObjectGuid::LowType const, CreatureData> const* NearestBm(bool allowDead = true);
    };

    class RpgBgTypeValue : public CalculatedValue<BattlegroundTypeId>
    {
    public:
        RpgBgTypeValue(PlayerbotAI* ai) : CalculatedValue(ai, "rpg bg type") {}

        virtual BattlegroundTypeId Calculate() override;
    };

    class FlagCarrierValue : public UnitCalculatedValue
    {
    public:
        FlagCarrierValue(PlayerbotAI* ai, bool sameTeam = false, bool ignoreRange = false) :
            UnitCalculatedValue(ai), sameTeam(sameTeam), ignoreRange(ignoreRange) {}

        virtual Unit* Calculate() override;

    private:
        bool sameTeam;
        bool ignoreRange;
    };
}
