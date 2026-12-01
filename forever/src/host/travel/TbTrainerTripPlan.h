#pragma once

// The trainer trip rule (issue #302), pure: no core header, so forever/tools/test_trainer_trip_plan.cpp runs it.
// The world half (forever/src/host/TbHostTravelPurposes.cpp) reads the facts from ObjectMgr and the bot, then asks here.

#include <cstdint>
#include <cmath>
#include <vector>

namespace tbhost
{
namespace travel
{

// What the trip decision knows about one bot, read on the world thread.
struct TrainerTripFacts
{
    bool freeBot = false;          // sRandomBotFacade.IsFreeBot: a pool bot nobody owns (the chooser asks the same)
    bool realPlayerMaster = false; // a real player commands it: it follows, it does not wander to a trainer
    bool parked = false;           // "no travel purpose until::trainer class" is still in the future (TrainerAction's park)
    bool anyLearnable = false;     // some class trainer teaches it a spell it can learn now, the price left out
    uint32_t cheapestRank = 0;     // the cheapest of those spells (only read when anyLearnable)
    uint32_t spendable = 0;        // TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS): what the visit may spend
    bool trainerInReach = false;   // an active trainer of those inside the window the search uses (ClassTrainerRequestMaxDistance)
};

// One learnable rank is worth the walk when the visit could pay for it. The same money the visit spends (`free money
// for::spells`, UINT32_MAX when training is free), never the whole purse, so a bot whose reserves hold back the gold
// does not walk to a trainer that then answers "too expensive".
inline bool RankFitsPurse(uint32_t cost, uint32_t spendable)
{
    return cost <= spendable;
}

// Everything but the reach: the reach probe (a destination search) is the costly part, so it only runs when this holds.
inline bool TrainerTripWorthProbing(TrainerTripFacts const& f)
{
    if (!f.freeBot || f.realPlayerMaster || f.parked || !f.anyLearnable)
        return false;
    return RankFitsPurse(f.cheapestRank, f.spendable);
}

// "should travel named::trainer class". The reach matters as on the Turtle side: without it a bot far from any of its
// trainers raised the need, the search came back empty and parked the purpose for a minute, every minute (~1000 empty
// searches in 20 min there). The need is also the walking trip's stored condition; a picked trainer is inside the window
// it was picked from, so it stays true on the way.
inline bool TrainerTripNeeded(TrainerTripFacts const& f)
{
    return TrainerTripWorthProbing(f) && f.trainerInReach;
}

// What the per-bot learnable list depends on, besides the static trainer data: the level, the spells the bot knows (a
// learn adds one, an unlearn or a talent reset removes some) and the skill values the class's rows require. Money is
// not in it: the price is compared against the cached rows on every ask.
struct TrainerStateKey
{
    uint32_t level = 0;
    std::vector<uint32_t> knownSpells;
    uint64_t requiredSkills = 0;

    bool operator==(TrainerStateKey const& o) const
    {
        return level == o.level && knownSpells == o.knownSpells && requiredSkills == o.requiredSkills;
    }
};

template <class HasSpell>
inline std::vector<uint32_t> TrainerSpellKnowledge(std::vector<uint32_t> const& relevant, HasSpell hasSpell)
{
    std::vector<uint32_t> known;
    for (uint32_t id : relevant)
        if (hasSpell(id))
            known.push_back(id);
    return known;
}

// What the core charges (Trainer::TeachSpell, TrainerSpellPrice): floor of the float product. 1000 x 0.95f is 950
// here, 949 in double; the trip must never think a rank is cheaper than the charge.
inline uint32_t TrainerTripPrice(uint32_t listPrice, float discount)
{
    return uint32_t(std::floor(float(listPrice) * discount));
}

// The need probe's reach answer over the search's points, nearest partition first. It never computes a route: the host
// verdict reads the route cache only (ClassTrainerPointRejection with routeCacheOnly), and a point whose route verdict is
// not cached is Cold. Cold, or more active points than the budget, answers yes and hands the pick to the sliced chooser
// (SetBestTargetSliced: deadline + resume), which computes and caches the route. Reject moves on; Accept answers yes.
enum class TrainerPointVerdict { Accept, Reject, Cold };

constexpr int kTrainerProbeGateBudget = 4;
inline constexpr char kTrainerRouteCold[] = "routecold";   // one address in every TU (C++17 inline variable)

template <class Points, class IsActive, class Verdict>
inline bool TrainerReachProbe(Points const& points, IsActive isActive, Verdict verdict, int budget = kTrainerProbeGateBudget)
{
    int gated = 0;
    for (auto const& point : points)
    {
        if (!isActive(point))
            continue;
        if (gated++ >= budget)
            return true;
        switch (verdict(point))
        {
            case TrainerPointVerdict::Accept:
            case TrainerPointVerdict::Cold:
                return true;
            case TrainerPointVerdict::Reject:
                break;
        }
    }
    return false;
}

// The cached list is rebuilt only when there is none yet or the key moved.
inline bool TrainerStateStale(bool cached, TrainerStateKey const& had, TrainerStateKey const& now)
{
    return !cached || !(had == now);
}

// One spell row of a trainer, as the host reads it for this bot.
struct TrainerRowFacts
{
    uint32_t cost = 0;          // Trainer::Spell::MoneyCost
    bool ownClassLine = false;  // the spell (or the spell a learn-spell row teaches) is on one of the bot's class skill lines
    bool learnableNow = false;  // not known, its class and race, its level, its skill and ability prerequisites
};

// A row counts for the class trainer trip only when it teaches a spell of the bot's own class that it can learn now. On
// ForeverCore every trainer row has Trainer::Type::None and a trainer without class spells answers the all-classes mask,
// so a riding or profession trainer passes a type or class-mask test: only the skill line tells them apart.
inline bool RowCountsForClassTrip(TrainerRowFacts const& row)
{
    return row.ownClassLine && row.learnableNow;
}

// Folds one row into the trip facts: anyLearnable and the cheapest counted rank.
inline void FoldTrainerRow(TrainerTripFacts& f, TrainerRowFacts const& row)
{
    if (!RowCountsForClassTrip(row))
        return;
    if (!f.anyLearnable || row.cost < f.cheapestRank)
        f.cheapestRank = row.cost;
    f.anyLearnable = true;
}

} // namespace travel
} // namespace tbhost
