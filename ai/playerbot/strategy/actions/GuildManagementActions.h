#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The guild kit's nearby-management row: the bot invites an unguilded real player it passes into its own guild,
    // when its rank holds the invite right and the guild still has room. TB's promote/demote offers and the guild-order
    // errands are separate features and stay out of this row.
    class GuildManageNearbyAction : public Action
    {
    public:
        GuildManageNearbyAction(PlayerbotAI* ai) : Action(ai, "guild manage nearby") {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };
}
