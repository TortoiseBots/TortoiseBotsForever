// Standalone policy check for the pool bots' helmet and cloak display
// (forever/src/host/TbHostCosmeticPure.h): a false setting hides the slot, a
// true setting shows it, and a hired or claimed bot keeps its own appearance.
//
// Build: g++ -std=c++17 -Wall -Wextra -Werror=return-type tools/test_cosmetic_visibility_policy.cpp -o /tmp/t
#include "../forever/src/host/TbHostCosmeticPure.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using tbhost::cosmetic::LoginInputs;
using tbhost::cosmetic::LoginPlan;
using tbhost::cosmetic::PlanLogin;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static LoginInputs Pool(bool showHelmet, bool showCloak)
{
    LoginInputs in;
    in.poolBot = true;
    in.showHelmet = showHelmet;
    in.showCloak = showCloak;
    return in;
}

int main()
{
    // The shipped defaults: a pool bot keeps its helmet and cloak.
    {
        LoginPlan const plan = PlanLogin(Pool(true, true));
        CHECK(plan.apply);
        CHECK(!plan.hideHelmet);
        CHECK(!plan.hideCloak);
    }

    // Either setting off hides that slot only.
    {
        LoginPlan const plan = PlanLogin(Pool(false, true));
        CHECK(plan.apply);
        CHECK(plan.hideHelmet);
        CHECK(!plan.hideCloak);
    }
    {
        LoginPlan const plan = PlanLogin(Pool(true, false));
        CHECK(plan.apply);
        CHECK(!plan.hideHelmet);
        CHECK(plan.hideCloak);
    }
    {
        LoginPlan const plan = PlanLogin(Pool(false, false));
        CHECK(plan.apply);
        CHECK(plan.hideHelmet);
        CHECK(plan.hideCloak);
    }

    // Hired companions and claimed guild bots keep their own visibility path,
    // whatever the two settings say.
    for (bool showHelmet : { false, true })
        for (bool showCloak : { false, true })
        {
            {
                LoginInputs in = Pool(showHelmet, showCloak);
                in.hired = true;
                LoginPlan const plan = PlanLogin(in);
                CHECK(!plan.apply);
                CHECK(!plan.hideHelmet);
                CHECK(!plan.hideCloak);
            }
            {
                LoginInputs in = Pool(showHelmet, showCloak);
                in.claimed = true;
                LoginPlan const plan = PlanLogin(in);
                CHECK(!plan.apply);
                CHECK(!plan.hideHelmet);
                CHECK(!plan.hideCloak);
            }
        }

    // A bot the pool did not log in is not touched either.
    {
        LoginInputs in = Pool(false, false);
        in.poolBot = false;
        LoginPlan const plan = PlanLogin(in);
        CHECK(!plan.apply);
        CHECK(!plan.hideHelmet);
        CHECK(!plan.hideCloak);
    }

    std::printf("cosmetic visibility policy: %d checks passed\n", checks);
    return 0;
}
