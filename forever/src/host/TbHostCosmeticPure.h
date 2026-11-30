// Core-free decision for the pool bots' helmet and cloak display
// (forever/src/host/TbHostCosmetic.cpp), tested by
// tools/test_cosmetic_visibility_policy.cpp.
//
// TortoiseBots re-applies AiPlayerbot.RandomBotShowHelmet/ShowCloak to random
// pool bots on every login, and leaves hired companions and claimed guild bots
// to their own visibility path. This header holds only that gate and the
// show -> hide inversion; the caller maps the answer onto ForeverCore's
// appearance fields.
#pragma once

namespace tbhost
{
namespace cosmetic
{

struct LoginInputs
{
    bool poolBot = false;       // logged in by the pool scheduler
    bool hired = false;         // a hired companion
    bool claimed = false;       // a claimed guild bot
    bool showHelmet = true;     // AiPlayerbot.RandomBotShowHelmet
    bool showCloak = true;      // AiPlayerbot.RandomBotShowCloak
};

struct LoginPlan
{
    bool apply = false;         // this login owns the bot's appearance
    bool hideHelmet = false;
    bool hideCloak = false;
};

inline LoginPlan PlanLogin(LoginInputs const& in)
{
    LoginPlan plan;
    plan.apply = in.poolBot && !in.hired && !in.claimed;
    if (!plan.apply)
        return plan;
    plan.hideHelmet = !in.showHelmet;
    plan.hideCloak = !in.showCloak;
    return plan;
}

} // namespace cosmetic
} // namespace tbhost
