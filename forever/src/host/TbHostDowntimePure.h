// Pure rules of the downtime town errand (`.bot downtime`): who may go, which leg comes next,
// when the window or one visit is over, what counts as junk, and the player-facing texts.
// Core-free, so forever/tools/test_downtime_policy.cpp exercises it standalone; the live window,
// the spawn index and the walking are host/TbHostDowntime.cpp.
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace tbhost
{
namespace downtime
{

enum class Errand : uint8_t
{
    None = 0,
    Trainer,
    Vendor,
    Repair
};

// Only a living, owned, non-autonomous alt gets the errands, and only while its owner stands with it.
enum class StartRefusal : uint8_t
{
    None = 0,
    Dead,
    NotOwnedAlt,
    Autonomous,
    NotTogether
};

// Every refusal a start can answer, in the order the player-facing code names them.
enum class Refusal : uint8_t
{
    None = 0,
    Disabled,
    NoBot,
    Dead,
    NotOwnedAlt,
    Autonomous,
    AlreadyOut,
    NotTogether,
    NothingNeeded,
    NothingInRange
};

inline constexpr uint32_t kTickMs = 2000;
inline constexpr uint32_t kVisitSeconds = 90;
// The distance at which a walk home is the long way round (the engine's own catch-up teleport uses 100 yd).
inline constexpr float kRecallDistanceYd = 100.0f;

inline constexpr uint32_t kDefaultMaxDistanceYd = 300;
inline constexpr uint32_t kMinMaxDistanceYd = 50;
inline constexpr uint32_t kMaxMaxDistanceYd = 1000;
inline constexpr uint32_t kDefaultMaxMinutes = 15;
inline constexpr uint32_t kMinMaxMinutes = 1;
inline constexpr uint32_t kMaxMaxMinutes = 60;

// ITEM_QUALITY_POOR (SharedDefines.h): the header stays core-free, so the caller passes the number.
inline constexpr uint32_t kPoorQuality = 0;

inline constexpr char const* kNoteFinished = "finished its errands";
inline constexpr char const* kNoteBrokeOff = "broke off its errands";
inline constexpr char const* kNoteHadToBreakOff = "had to break off its errands";
inline constexpr char const* kNoteGaveUp = "gave up on the rest of its errands";

inline StartRefusal CheckStart(bool alive, bool ownedAlt, bool hired, bool randomPool, bool autonomous, bool together)
{
    // Whose bot it is comes first: a dead bot the caller may not send anywhere is refused for ownership,
    // not for its health (a party bot that is not the caller's own alt).
    if (!ownedAlt || hired || randomPool)
        return StartRefusal::NotOwnedAlt;
    if (autonomous)
        return StartRefusal::Autonomous;
    if (!alive)
        return StartRefusal::Dead;
    if (!together)
        return StartRefusal::NotTogether;
    return StartRefusal::None;
}

// Two characters are together when they share the map and, on an instance map, the instance too.
inline bool SamePlace(uint32_t mapA, uint32_t instanceA, uint32_t mapB, uint32_t instanceB)
{
    return mapA == mapB && instanceA == instanceB;
}

// The arm belongs to the map it was picked on. Map 0 (Eastern Kingdoms) is a map like any other, so both
// ids are compared: a truthy "there is an armed map" test would let an errand armed there survive a trip elsewhere.
inline bool ArmStranded(uint32_t armedMap, uint32_t currentMap)
{
    return armedMap != currentMap;
}

// Trainer first, then the junk vendor, then repair. An errand already tried in this window is
// never picked again: a failed walk must not loop.
inline Errand NextErrand(std::vector<Errand> const& tried, bool trainerNeeded, bool vendorNeeded, bool repairNeeded)
{
    auto const wasTried = [&tried](Errand errand)
    {
        for (Errand const t : tried)
            if (t == errand)
                return true;
        return false;
    };

    if (trainerNeeded && !wasTried(Errand::Trainer))
        return Errand::Trainer;
    if (vendorNeeded && !wasTried(Errand::Vendor))
        return Errand::Vendor;
    if (repairNeeded && !wasTried(Errand::Repair))
        return Errand::Repair;
    return Errand::None;
}

inline bool ErrandDone(Errand errand, bool trainerNeeded, bool vendorNeeded, bool repairNeeded)
{
    switch (errand)
    {
        case Errand::Trainer: return !trainerNeeded;
        case Errand::Vendor: return !vendorNeeded;
        case Errand::Repair: return !repairNeeded;
        default: return true;
    }
}

// The window cap counts whole seconds from the start; equality is already expired.
inline bool WindowExpired(time_t startedAt, time_t now, uint32_t capSeconds)
{
    return now - startedAt >= static_cast<time_t>(capSeconds);
}

// A visit deadline of 0 means "not set yet". Equality is already expired.
inline bool VisitExpired(time_t deadline, time_t now)
{
    return deadline != 0 && now >= deadline;
}

// Where an ending window puts the bot. `Owner` is the only way back into an instance (the engine's
// catch-up never enters one) and is taken whenever the two are not together; `Start` is the give-up
// trip home, and only when the walk back would be the long way round.
enum class Recall : uint8_t
{
    None = 0,
    Start,
    Owner
};

inline Recall PlanRecall(bool gaveUp, bool ownerKnown, uint32_t botMap, uint32_t botInstance,
    uint32_t ownerMap, uint32_t ownerInstance, float distanceFromStartYd, float returnDistanceYd)
{
    if (ownerKnown && !SamePlace(botMap, botInstance, ownerMap, ownerInstance))
        return Recall::Owner;
    if (gaveUp && distanceFromStartYd > returnDistanceYd)
        return Recall::Start;
    return Recall::None;
}

// A hand-off that the core refuses for a passing reason (either side in combat, a teleport already running,
// a dead owner that will revive) is kept and retried; the window is bounded so a bot never chases an owner
// that stays unreachable.
inline constexpr uint32_t kHandoffSeconds = 300;
inline constexpr uint32_t kHandoffRetrySeconds = 2;
// A worldport acknowledgement that refuses the instance (it filled while the bot was on its way) ports the
// bot home: each such try costs it a round trip, so only a few are made before the owner hears it failed.
inline constexpr uint32_t kHandoffLostTries = 3;

inline bool TransientRecallRefusal(std::string_view code)
{
    return code == "in-combat" || code == "teleporting" || code == "in-flight" || code == "dead";
}

// A retry deadline of 0 means "not set"; equality is already expired.
inline bool HandoffExpired(time_t deadline, time_t now)
{
    return deadline != 0 && now >= deadline;
}

// A hand-back's owner. `Gone` (logged out) is the only state that drops the hand-back silently. A `Loading`
// owner is between maps: the core removes a player from its old map before the portal's acknowledgement, so
// an owner on a dungeon loading screen is out of the world for its whole length, and the hand-back waits.
enum class HandoffOwner : uint8_t
{
    Here = 0,
    Loading,
    Gone,
    Battleground
};

inline HandoffOwner OwnerHandoffState(bool connected, bool inWorld, bool teleporting, bool battleground)
{
    if (!connected)
        return HandoffOwner::Gone;
    if (battleground)
        return HandoffOwner::Battleground;
    if (!inWorld || teleporting)
        return HandoffOwner::Loading;
    return HandoffOwner::Here;
}

// A started teleport to the owner is not an arrival. The worldport acknowledgement checks admission again
// (an instance that filled while the bot was in transit sends the bot to its homebind instead), so only the
// map and instance the core landed the bot on confirm the hand-back.
enum class Arrival : uint8_t
{
    InTransit = 0,
    Arrived,
    Lost
};

inline Arrival HandoffArrival(bool teleporting, uint32_t botMap, uint32_t botInstance,
    uint32_t wantedMap, uint32_t wantedInstance)
{
    if (teleporting)
        return Arrival::InTransit;
    return SamePlace(botMap, botInstance, wantedMap, wantedInstance) ? Arrival::Arrived : Arrival::Lost;
}

// Whether a hand-back has another try left after this many refused landings.
inline bool HandoffRetryAllowed(uint32_t lostLandings)
{
    return lostLandings < kHandoffLostTries;
}

// How an end of the window hands the bot back. `ToOwner` is the run's own end (finished, gave up, had to
// break off, switched off): recall the bot to its owner and keep a retry until the core has landed it there.
// `ToOrder` is an end an accepted owner order caused: one recall try, but no retry, since the order runs the
// bot where it stands and a retry would chase a return the order already dropped.
enum class HandBack : uint8_t
{
    ToOwner = 0,
    ToOrder
};

inline std::string HandoffWaitingLine(std::string const& botName, std::string const& note)
{
    return botName + " " + note + " and is trying to get back to you.";
}

inline std::string HandoffFailedLine(std::string const& botName, std::string const& note)
{
    return botName + " " + note + " but could not get back to you: it waits where it stopped.";
}

// A hand-back the instance refused at the worldport acknowledgement: the core sent the bot home instead.
inline std::string HandoffRefusedLine(std::string const& botName)
{
    return botName + " could not get in where you are and was sent home.";
}

// An end an accepted order caused: the bot takes the order where it stands, so it is not "on its way back".
inline std::string OrderEndLine(std::string const& botName, std::string const& note)
{
    return botName + " " + note + " for your order.";
}

// The shared vendorable-junk rule: a bag-only grey with a sell price that is neither soulbound nor
// worn. The need probe and the sale use this one predicate so they cannot disagree.
inline bool IsJunk(uint32_t quality, uint32_t sellPrice, bool soulbound, bool equipped)
{
    return quality == kPoorQuality && sellPrice > 0 && !soulbound && !equipped;
}

inline char const* ErrandName(Errand errand)
{
    switch (errand)
    {
        case Errand::Trainer: return "train spells";
        case Errand::Vendor: return "sell junk";
        case Errand::Repair: return "repair gear";
        default: return "errand";
    }
}

inline std::string RefusalCode(Refusal refusal)
{
    switch (refusal)
    {
        case Refusal::Disabled: return "disabled";
        case Refusal::NoBot: return "no-bot";
        case Refusal::Dead: return "dead";
        case Refusal::NotOwnedAlt: return "not-own-alt";
        case Refusal::Autonomous: return "autonomous";
        case Refusal::AlreadyOut: return "already-out";
        case Refusal::NotTogether: return "not-together";
        case Refusal::NothingNeeded: return "nothing-needed";
        case Refusal::NothingInRange: return "nothing-in-range";
        default: return "failed";
    }
}

inline std::string RefusalText(Refusal refusal, std::string const& botName)
{
    switch (refusal)
    {
        case Refusal::Disabled:
            return "the town errand is switched off (TortoiseBots.World.Downtime is 0).";
        case Refusal::NoBot:
            return "no online owned bot by that name.";
        case Refusal::Dead:
            return botName + " is dead.";
        case Refusal::NotOwnedAlt:
            return botName + " is not one of your own alts.";
        case Refusal::Autonomous:
            return botName + " already plays on its own and runs its own errands.";
        case Refusal::AlreadyOut:
            return botName + " is already out on its errands.";
        case Refusal::NotTogether:
            return botName + " is not with you: the town errand starts only where you both stand.";
        case Refusal::NothingNeeded:
            return botName + " needs nothing: no affordable spell rank, no junk, no repairs.";
        case Refusal::NothingInRange:
            return botName + " cannot reach a class trainer or a vendor from here: nothing in range.";
        default:
            return "the errand did not start.";
    }
}

inline std::string StartLine(std::string const& botName, std::string const& errands)
{
    return botName + " is off on its errands: " + errands + ". It comes back to you afterwards.";
}

inline std::string EndLine(std::string const& botName, std::string const& note)
{
    return botName + " " + note + " and is on its way back to you.";
}

// One line per finished leg. An errand that changed nothing still says so.
inline std::string LegLine(Errand errand, std::string const& botName, uint32_t count)
{
    switch (errand)
    {
        case Errand::Trainer:
            return count ? botName + " learned " + std::to_string(count) + (count == 1 ? " spell rank" : " spell ranks") +
                               " at the trainer."
                         : botName + " had nothing to learn at the trainer.";
        case Errand::Vendor:
            return count ? botName + " sold " + std::to_string(count) + (count == 1 ? " junk item." : " junk items.")
                         : botName + " had no junk to sell.";
        case Errand::Repair:
            return count ? botName + " repaired its gear." : botName + " had nothing to repair.";
        default:
            return {};
    }
}

} // namespace downtime
} // namespace tbhost
