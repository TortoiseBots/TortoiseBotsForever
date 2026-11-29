#pragma once
#include "playerbot/PlayerbotAI.h"
#include "EquipAction.h"

namespace ai
{
    class OutfitAction : public EquipAction
    {
    public:
        OutfitAction(PlayerbotAI* ai) : EquipAction(ai, "outfit") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

    private:
        void List(Player* requester);
        void Save(std::string const& name, ItemIds const& outfit);
        void Update(std::string const& name);
    };
}
