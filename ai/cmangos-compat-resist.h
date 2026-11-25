// Turtle side of the both-core helpers for the resistance-gear swap (issue #20). ForeverCore side:
// forever/src/compat/TbCompat_Resist.h.
//
// The swap needs the ForeverCore host module (host/TbResistGear.cpp), which the Turtle core does not build, so every
// helper is the inert answer here: no hold, no swap, no boss school, the feature off and no range. The Turtle core's own
// auto-equip path is untouched.
#pragma once

#include "Common.h"   // the Turtle core's shared types (uint32); Define.h is a ForeverCore header
#include "playerbot/policy/raid/ResistArmPolicy.h"   // ai::ListedBoss / ai::HeldBossFacts, the facts' shape

class Player;

inline bool ResistGearHoldingCompat(Player*)
{
    return false;
}

inline bool ResistGearApplyCompat(Player*, int, uint32)
{
    return false;
}

inline bool ResistGearRestoreCompat(Player*, char const*)
{
    return false;
}

inline bool ResistGearReleasingCompat(Player*)
{
    return false;
}

inline int ResistGearSchoolForCompat(uint32)
{
    return 0;
}

inline bool ResistGearEnabledCompat()
{
    return false;
}

inline bool ResistGearEligibleCompat(Player*)
{
    return false;
}

inline uint32 ResistGearRangeCompat()
{
    return 0;
}

inline uint32 ResistGearReleaseSecondsCompat()
{
    return 0;
}

inline ai::ListedBoss ResistGearListedBossWithinCompat(Player*, uint32)
{
    return ai::ListedBoss{};
}

inline ai::HeldBossFacts ResistGearHeldBossFactsCompat(Player*, uint32, uint32)
{
    return ai::HeldBossFacts{};
}

inline uint32 ResistGearNowSecondsCompat()
{
    return 0;
}

inline bool ResistGearWipedCompat(Player*)
{
    return false;
}

inline void ResistGearClearWipedCompat(Player*)
{
}
