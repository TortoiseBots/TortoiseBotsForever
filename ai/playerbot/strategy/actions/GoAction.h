#pragma once
#include "playerbot/PlayerbotAI.h"
#include "MovementActions.h"
#include "playerbot/strategy/NamedObjectContext.h"

namespace ai
{
    class TravelDestination;

    // The `go` / `where` whisper word: reports where the bot is, walks it to a unit or map coordinate, or sends it
    // travelling to a named destination.
    class GoAction : public MovementAction, Qualified
    {
    public:
        GoAction(PlayerbotAI* ai, std::string name = "go") : MovementAction(ai, name), Qualified() {}
        virtual bool Execute(Event& event) override;
        virtual bool isPossible() override { return true; }
        virtual bool isUseful() override { return true; }
        virtual bool isUsefulWhenStunned() override { return true; }

    private:
        void TellWhere(Player* requester) const;
        bool TravelTo(const std::string& destination, Player* requester) const;
        bool MoveToUnit(const std::string& param, Player* requester);
        bool MoveToGps(const std::string& param, Player* requester);
    };
}
