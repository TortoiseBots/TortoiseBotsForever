#pragma once
#include "playerbot/strategy/Strategy.h"

namespace ai
{
    // A classic raid's strategy: the map switch in the dungeon strategy keeps exactly one of the family armed while
    // the bot is inside. This round the strategy carries only the per-encounter fight switch; a raid's own encounter
    // rows and movements arrive with its raid ticket.
    class RaidDungeonStrategy : public Strategy
    {
    public:
        RaidDungeonStrategy(PlayerbotAI* ai, const char* name) : Strategy(ai), name(name) {}
        std::string getName() override { return name; }

    protected:
        void InitCombatTriggers(std::list<TriggerNode*>& triggers) override;

        std::string name;
    };

    class OnyxiasLairDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        OnyxiasLairDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "onyxia's lair") {}
    };

    class MoltenCoreDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        MoltenCoreDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "molten core") {}
    };

    class BlackwingLairDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        BlackwingLairDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "blackwing lair") {}

    private:
        void InitCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitReactionTriggers(std::list<TriggerNode*>& triggers) override;
    };

    class NaxxramasDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        NaxxramasDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "naxxramas") {}
    };

    class ZulgurubDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        ZulgurubDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "zul'gurub") {}
    };

    class RuinsOfAhnqirajDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        RuinsOfAhnqirajDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "ruins of ahn'qiraj") {}
    };

    class AhnqirajTempleDungeonStrategy : public RaidDungeonStrategy
    {
    public:
        AhnqirajTempleDungeonStrategy(PlayerbotAI* ai) : RaidDungeonStrategy(ai, "ahn'qiraj temple") {}
    };

    // The per-encounter layer every raid strategy switches on while an engaged boss has live rule rows. Its Onyxia's
    // Lair rows are the air phase (the fight switch itself is what a raid's encounter work hooks into); another raid's
    // rows arrive with its own ticket.
    class RaidBossFightStrategy : public Strategy
    {
    public:
        RaidBossFightStrategy(PlayerbotAI* ai) : Strategy(ai) {}
        std::string getName() override { return "raid boss fight"; }

    private:
        void InitCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitNonCombatTriggers(std::list<TriggerNode*>& triggers) override;
        void InitDeadTriggers(std::list<TriggerNode*>& triggers) override;
        void InitReactionTriggers(std::list<TriggerNode*>& triggers) override;
        void InitCombatMultipliers(std::list<Multiplier*>& multipliers) override;
    };
}
