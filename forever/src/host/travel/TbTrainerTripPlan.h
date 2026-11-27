#pragma once

// The trainer trip rule (issue #302), pure: no core header, so forever/tools/test_trainer_trip_plan.cpp runs it.
// The world half (forever/src/host/TbHostTravelPurposes.cpp) reads the facts from ObjectMgr and the bot, then asks here.

#include <cstdint>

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
};

// One learnable rank is worth the walk when the visit could pay for it. The same money the visit spends (`free money
// for::spells`, UINT32_MAX when training is free), never the whole purse, so a bot whose reserves hold back the gold
// does not walk to a trainer that then answers "too expensive".
inline bool RankFitsPurse(uint32_t cost, uint32_t spendable)
{
    return cost <= spendable;
}

// "should travel named::trainer class".
inline bool TrainerTripNeeded(TrainerTripFacts const& f)
{
    if (!f.freeBot || f.realPlayerMaster || f.parked || !f.anyLearnable)
        return false;
    return RankFitsPurse(f.cheapestRank, f.spendable);
}

} // namespace travel
} // namespace tbhost
