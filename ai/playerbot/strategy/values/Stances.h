#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "Formations.h"

namespace ai
{
    class Stance : public Formation
    {
    public:
        Stance(PlayerbotAI* ai, std::string name) : Formation (ai, name) {}
        virtual ~Stance() {}
    protected:
        virtual Unit* GetTarget();
        virtual WorldPosition GetLocationInternal() = 0;
        virtual WorldPosition GetNearLocation(float angle, float distance);

    public:
        virtual WorldPosition GetLocation() override;
        virtual std::string GetTargetName() override { return "current target"; }
        virtual float GetMaxDistance() override { return sPlayerbotAIConfig.contactDistance; }
    };

    class MoveStance : public Stance
    {
    public:
        MoveStance(PlayerbotAI* ai, std::string name) : Stance (ai, name) {}

    protected:
        virtual WorldPosition GetLocationInternal() override;
        virtual float GetAngle() = 0;

    public:
    };


    class StanceValue : public ManualSetValue<Stance*>
	{
	public:
        StanceValue(PlayerbotAI* ai);
        ~StanceValue() override { if (value) { delete value; value = NULL; } }
        virtual void Reset() override;
        virtual std::string Save() override;
        virtual bool Load(std::string value) override;
    };

    class SetStanceAction : public ChatCommandAction
    {
    public:
        SetStanceAction(PlayerbotAI* ai) : ChatCommandAction(ai, "set Stance") {}
        virtual bool Execute(Event& event) override;
    };
};
