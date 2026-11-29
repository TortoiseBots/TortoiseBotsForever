#pragma once

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/Action.h"
#include "runtime/policy/provision/MimicConsumablePolicy.h"

#include <cstdint>

namespace ai
{
    // Copy the master's consumable: the host's item-use hook hands this bot the
    // item entry the master used, the policy picks the class/spec/level
    // equivalent, and the bot casts that item's on-use spell without carrying
    // the item. Active only with the "mimic consumables" strategy
    // (`.bot behavior <bot> mimic on`, off by default), out of combat only.
    class MimicConsumableAction : public Action
    {
    public:
        MimicConsumableAction(PlayerbotAI* ai) : Action(ai, "mimic consumable") {}

        bool Execute(Event& event) override;
        bool isPossible() override;
        bool isUseful() override;

        // Above this many bots on one master no bot whispers; the master gets an
        // order summary instead of one line per bot.
        static constexpr uint32_t kMaxWhisperBots = 4;

    private:
        uint32_t ResolveBotItem(TortoiseBots::MimicPurpose purpose, uint32_t masterItemId,
            TortoiseBots::MimicResolution const& resolution);
        bool ApplyWeaponImbue(uint32_t stoneItemId);
        bool CastMimicItem(uint32_t botItemId, bool withEatEmote);
        void RemoveConflictingAura(TortoiseBots::MimicPurpose purpose, uint32_t botItemId);
        void Feedback(char const* itemName, bool silent);
    };
}
