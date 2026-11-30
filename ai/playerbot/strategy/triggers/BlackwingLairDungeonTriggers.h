#pragma once

#include "playerbot/strategy/Trigger.h"

namespace ai
{
    // The suppression room sequence: a ready suppression device is in sight and
    // the rogue is not stealthed yet; a device is in sight but not close; a
    // device is close enough to disarm. Every trigger is a no-op for a bot that
    // is not a rogue with Stealth and Disarm Trap.
    class SuppressionDeviceNeedStealthTrigger : public Trigger
    {
    public:
        SuppressionDeviceNeedStealthTrigger(PlayerbotAI* ai) : Trigger(ai, "suppression device need stealth", 1) {}
        bool IsActive() override;
    };

    class SuppressionDeviceInSightTrigger : public Trigger
    {
    public:
        SuppressionDeviceInSightTrigger(PlayerbotAI* ai) : Trigger(ai, "suppression device in sight", 1) {}
        bool IsActive() override;
    };

    class SuppressionDeviceCloseTrigger : public Trigger
    {
    public:
        SuppressionDeviceCloseTrigger(PlayerbotAI* ai) : Trigger(ai, "suppression device close", 1) {}
        bool IsActive() override;
    };

    // Razorgore: a ranged bot outside the cone inside 15 yd backs off while the
    // boss is uncontrolled and the bot is not its victim.
    class RazorgoreRangedTrigger : public Trigger
    {
    public:
        RazorgoreRangedTrigger(PlayerbotAI* ai) : Trigger(ai, "razorgore ranged", 1) {}
        bool IsActive() override;
    };

    // Broodlord: a ranged non-victim inside 18 yd steps out (Blast Wave).
    class BroodlordRangedTrigger : public Trigger
    {
    public:
        BroodlordRangedTrigger(PlayerbotAI* ai) : Trigger(ai, "broodlord ranged", 1) {}
        bool IsActive() override;
    };

    // Chromaggus: a bot carrying Brood Affliction: Bronze (23170) uses sand.
    class ChromaggusBronzeAfflictionTrigger : public Trigger
    {
    public:
        ChromaggusBronzeAfflictionTrigger(PlayerbotAI* ai) : Trigger(ai, "chromaggus bronze affliction", 1) {}
        bool IsActive() override;
    };

    // Nefarian: a mage carrying Wild Magic (23410) casts Ice Block.
    class NefarianWildMagicTrigger : public Trigger
    {
    public:
        NefarianWildMagicTrigger(PlayerbotAI* ai) : Trigger(ai, "nefarian wild magic", 1) {}
        bool IsActive() override;
    };
}
