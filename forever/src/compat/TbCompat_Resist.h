// ForeverCore side of the both-core helpers for the resistance-gear swap (issue #20): the hold, the swap, the boss
// entry's school and the feature's settings, as the engine-side files ask them. Turtle side: ai/cmangos-compat-resist.h
// (every answer inert).
//
// The host module is the one owner of the state (host/TbResistGear.h); these inline functions are only the names the
// engine's side uses, so a Turtle build reads the same call sites as no-ops instead of needing a second implementation.
#pragma once

#include "host/TbResistGear.h"
#include "playerbot/policy/raid/ResistArmPolicy.h"   // ai::ListedBoss / ai::HeldBossFacts, the facts' shape

// The bot is wearing a resist set this module put on it (the auto-equip gate in TbCompat_W6.h asks this).
inline bool ResistGearHoldingCompat(Player* bot)
{
    return TortoiseBots::resistgear::Holding(bot);
}

// Puts the school's set on for the boss the arming row named (the action "resist gear on").
inline bool ResistGearApplyCompat(Player* bot, int school, uint32 bossEntry)
{
    return TortoiseBots::resistgear::Apply(bot, school, bossEntry);
}

// A restore was asked for this hold and did not finish: the host's world tick owns the retries, so the brain asks once.
inline bool ResistGearReleasingCompat(Player* bot)
{
    return TortoiseBots::resistgear::Releasing(bot);
}

// Puts the bot's own pieces back (the action "resist gear off", and a logout).
inline bool ResistGearRestoreCompat(Player* bot, char const* why)
{
    return TortoiseBots::resistgear::Restore(bot, why);
}

// The school a boss entry asks for (2 fire, 3 nature, 4 frost, 5 shadow, ...); 0 when the boss is not on the list.
inline int ResistGearSchoolForCompat(uint32 entry)
{
    return TortoiseBots::resistgear::SchoolFor(entry);
}

// Whether the feature is on (the brain's rows are given to a bot only while it is, and every trigger asks it again).
inline bool ResistGearEnabledCompat()
{
    return TortoiseBots::resistgear::Enabled();
}

// A host bot on a raid map in a group with a real player: the condition the arming trigger and the world tick share.
inline bool ResistGearEligibleCompat(Player* bot)
{
    return TortoiseBots::resistgear::Eligible(bot);
}

// The arming distance and the release delay, both read from the config at load.
inline uint32 ResistGearRangeCompat()
{
    return TortoiseBots::resistgear::Range();
}

inline uint32 ResistGearReleaseSecondsCompat()
{
    return TortoiseBots::resistgear::ReleaseSeconds();
}

// The nearest listed boss inside `range` of the bot: the arming row's set, and the same boss the release's "wrong
// school" reason names.
inline ai::ListedBoss ResistGearListedBossWithinCompat(Player* bot, uint32 range)
{
    TortoiseBots::resistgear::BossInRange const boss = TortoiseBots::resistgear::NearestListedBossWithin(bot, range);
    ai::ListedBoss listed;
    listed.entry = boss.entry;
    listed.school = boss.school;
    listed.distance = boss.distance;
    return listed;
}

// The held set's own boss and school: alive, inside the wider release range, an unloaded armed boss, or another school's
// boss at the arming distance.
inline ai::HeldBossFacts ResistGearHeldBossFactsCompat(Player* bot, uint32 armRange, uint32 releaseRange)
{
    TortoiseBots::resistgear::HeldBossFacts const held = TortoiseBots::resistgear::HeldBossFactsFor(bot, armRange, releaseRange);
    ai::HeldBossFacts facts;
    facts.alive = held.alive;
    facts.withinReleaseRange = held.withinReleaseRange;
    facts.unloaded = held.unloaded;
    facts.otherSchoolNearest = held.otherSchoolNearest;
    return facts;
}

// The release delay is measured on the world tick's clock, not the wall clock.
inline uint32 ResistGearNowSecondsCompat()
{
    return TortoiseBots::resistgear::NowSeconds();
}

// The bot died with the set on: the hold stays through the wipe and the run back while a listed boss is alive.
inline bool ResistGearWipedCompat(Player* bot)
{
    return TortoiseBots::resistgear::Wiped(bot);
}

inline void ResistGearClearWipedCompat(Player* bot)
{
    TortoiseBots::resistgear::ClearWiped(bot);
}
