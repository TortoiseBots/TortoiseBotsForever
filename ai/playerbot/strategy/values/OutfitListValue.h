#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"

#include <list>
#include <string>

namespace ai
{
    // TB's saved outfit sets: one "name=id,id,..." string per set, persisted as a manual value through
    // PlayerbotDbStore (the "outfit list" row) and read by PlayerbotAI::InventoryFindOutfitItems.
    typedef std::list<std::string> Outfit;

    class OutfitListValue : public ManualSetValue<Outfit&>
    {
    public:
        OutfitListValue(PlayerbotAI* ai, std::string name = "outfit list") : ManualSetValue<Outfit&>(ai, list, name) {}

        virtual std::string Save() override;
        virtual bool Load(std::string value) override;

    private:
        Outfit list;
    };
}
