#pragma once
#include "playerbot/PlayerbotAI.h"
#include "GenericActions.h"

namespace ai
{
    // The free-bot group kit's two invite rows. TBF keeps its own bot parties (the quest-group host forms those), so this
    // kit invites real players only: a nearby one, or a guildmate of the bot's guild.
    // The same class answers the `invite` whisper word: asks the named player (or the one who asked) into the bot's party.
    class InviteToGroupAction : public Action
    {
    public:
        InviteToGroupAction(PlayerbotAI* ai, std::string name = "invite") : Action(ai, name) {}
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
        virtual bool isUsefulWhenStunned() override { return true; }

        bool Invite(Player* player);

    protected:
        // The bot-side gates shared by both rows: no claimed guild bot, no battleground or queue, no dungeon crew, no
        // active player master, and the bot must be the party's leader with a free seat.
        bool BotMayInvite();

        // What the pure rule needs about one candidate.
        bool CandidateFits(Player* player, float reachYd, int maxLevelGap, bool enabled);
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

    // The `join` whisper word: accepts a standing party invitation.
    class JoinGroupAction : public ChatCommandAction
    {
    public:
        JoinGroupAction(PlayerbotAI* ai) : ChatCommandAction(ai, "join") {}
        virtual bool Execute(Event& event) override;
    };
}
