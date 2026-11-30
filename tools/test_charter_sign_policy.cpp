// Standalone test for the charter-offer decision of a bot that is not a player's own alt
// (forever/src/host/TbHostCharterSignPure.h): the signature and each decline.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_charter_sign_policy.cpp -o /tmp/test_charter_sign_policy
//   /tmp/test_charter_sign_policy
#include "../forever/src/host/TbHostCharterSignPure.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace tbhost::charter;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

namespace
{
OfferFacts Allowed()
{
    OfferFacts f;
    f.petition = true;
    f.offered = true;
    f.inGuild = false;
    f.invited = false;
    f.hired = false;
    f.securityKnown = true;
    f.allowed = true;
    return f;
}
} // namespace

int main()
{
    // An allowed inviter and every other fact right: the bot signs.
    CHECK(DecideOffer(Allowed()) == OfferVerdict::Accept);
    CHECK(Accepted(DecideOffer(Allowed())));

    // A guilded bot never signs.
    {
        OfferFacts f = Allowed();
        f.inGuild = true;
        CHECK(DecideOffer(f) == OfferVerdict::InGuild);
        CHECK(!Accepted(DecideOffer(f)));
    }

    // A bot with a standing guild invite never signs: the core would leave it in that guild right after the signature.
    {
        OfferFacts f = Allowed();
        f.invited = true;
        CHECK(DecideOffer(f) == OfferVerdict::AlreadyInvited);
    }

    // A hired companion never signs, even when its security check would allow the player.
    {
        OfferFacts f = Allowed();
        f.hired = true;
        CHECK(DecideOffer(f) == OfferVerdict::Hired);
        CHECK(!Accepted(DecideOffer(f)));
    }

    // A stranger the security check refuses is not signed for.
    {
        OfferFacts f = Allowed();
        f.allowed = false;
        CHECK(DecideOffer(f) == OfferVerdict::NotAllowed);
    }

    // A bot without an engine AI cannot ask its security check, so it fails closed instead of signing unasked.
    {
        OfferFacts f = Allowed();
        f.securityKnown = false;
        f.allowed = false;
        CHECK(DecideOffer(f) == OfferVerdict::NoSecurity);
    }

    // A charter that no longer exists is not signed.
    {
        OfferFacts f = Allowed();
        f.petition = false;
        CHECK(DecideOffer(f) == OfferVerdict::NoCharter);
    }

    // The signature list alone authorizes nothing: without the captured offer there is no sender to check.
    {
        OfferFacts f = Allowed();
        f.offered = false;
        CHECK(DecideOffer(f) == OfferVerdict::NotOffered);
    }

    // Every code is a distinct, non-empty log word.
    {
        char const* const codes[] = {
            VerdictCode(OfferVerdict::Accept),
            VerdictCode(OfferVerdict::NoCharter),
            VerdictCode(OfferVerdict::NotOffered),
            VerdictCode(OfferVerdict::InGuild),
            VerdictCode(OfferVerdict::AlreadyInvited),
            VerdictCode(OfferVerdict::Hired),
            VerdictCode(OfferVerdict::NoSecurity),
            VerdictCode(OfferVerdict::NotAllowed),
        };
        for (std::size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i)
        {
            CHECK(codes[i] != nullptr && codes[i][0] != '\0');
            for (std::size_t j = i + 1; j < sizeof(codes) / sizeof(codes[0]); ++j)
                CHECK(std::strcmp(codes[i], codes[j]) != 0);
        }
        CHECK(std::strcmp(VerdictCode(OfferVerdict::Accept), "accept") == 0);
        CHECK(std::strcmp(VerdictCode(OfferVerdict::Hired), "hired") == 0);
    }

    std::printf("charter sign policy: %d checks passed\n", checks);
    return 0;
}
