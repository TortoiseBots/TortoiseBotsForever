// Cast request policy unit test: the spell word of a parameter, the decimal id
// it names, and which sources cast on the bot itself.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_cast_request_policy.cpp -o /tmp/test_cast_request_policy
//   /tmp/test_cast_request_policy

#include "../ai/playerbot/CastRequestPolicy.h"

#include <cstdio>

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        return 1; \
    } \
} while (0)

int main()
{
    // The whole parameter when it is a name (a spell name may carry spaces);
    // the trailing id when a formatted target stands in front of it. A bare
    // trailing number is not pulled out, so "7266 1" is never spell 1.
    CHECK(ai::castreq::SpellWord("12345") == "12345");
    CHECK(ai::castreq::SpellWord(" 12345 ") == "12345");
    CHECK(ai::castreq::SpellWord("conjure water") == "conjure water");
    CHECK(ai::castreq::SpellWord("[Player] 7266") == "7266");
    CHECK(ai::castreq::SpellWord("|Hfound:1/2:3:|h[Name]|h|r 7266") == "7266");
    CHECK(ai::castreq::SpellWord("[Player] conjure water") == "[Player] conjure water");
    CHECK(ai::castreq::SpellWord("7266 1") == "7266 1");
    CHECK(ai::castreq::SpellWord("") == "");
    CHECK(ai::castreq::SpellWord("   \t ") == "");

    // Decimal ids only: junk, signs, zero and ten digits are not ids.
    CHECK(ai::castreq::SpellIdWord("12345") == 12345);
    CHECK(ai::castreq::SpellIdWord("999999999") == 999999999);
    CHECK(ai::castreq::SpellIdWord("") == 0);
    CHECK(ai::castreq::SpellIdWord("0") == 0);
    CHECK(ai::castreq::SpellIdWord("12a") == 0);
    CHECK(ai::castreq::SpellIdWord("-1") == 0);
    CHECK(ai::castreq::SpellIdWord("1000000000") == 0);
    CHECK(ai::castreq::SpellIdWord("conjure water") == 0);

    // The two service sources always cast on the bot itself; a whisper is free
    // to follow the caller's target.
    CHECK(ai::castreq::CastsOnSelf("service portal"));
    CHECK(ai::castreq::CastsOnSelf("service conjure"));
    CHECK(!ai::castreq::CastsOnSelf("cast"));
    CHECK(!ai::castreq::CastsOnSelf("service"));
    CHECK(!ai::castreq::CastsOnSelf(""));

    return 0;
}
