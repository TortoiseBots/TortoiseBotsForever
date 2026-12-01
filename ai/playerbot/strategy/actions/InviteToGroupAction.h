#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // Both the `invite` whisper word and the base for the free-bot group kit's two invite rows (nearby and guild).
    class InviteToGroupAction : public ChatCommandAction
    {
    public:
        InviteToGroupAction(PlayerbotAI* ai, std::string name = "invite") : ChatCommandAction(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUsefulWhenStunned() override { return true; }

        bool Invite(Player* player);

    protected:
        // The bot-side gates shared by the free-bot invite rows: no claimed guild bot, no battleground or queue,
        // no dungeon crew, no active player master, and the bot must be the party's leader with a free seat.
        bool BotMayInvite();

        // What the pure rule needs about one candidate.
        bool CandidateFits(Player* player, float reachYd, int maxLevelGap, bool enabled);
    };

    // The `join` whisper word: accepts a standing party invitation.
    class JoinGroupAction : public ChatCommandAction
    {
    public:
        JoinGroupAction(PlayerbotAI* ai) : ChatCommandAction(ai, "join") {}
        virtual bool Execute(Event& event) override;
    };

    class InviteNearbyToGroupAction : public InviteToGroupAction
    {
    public:
        InviteNearbyToGroupAction(PlayerbotAI* ai, std::string name = "invite nearby") : InviteToGroupAction(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };

    class InviteGuildToGroupAction : public InviteNearbyToGroupAction
    {
    public:
        InviteGuildToGroupAction(PlayerbotAI* ai, std::string name = "invite guild") : InviteNearbyToGroupAction(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };
}
