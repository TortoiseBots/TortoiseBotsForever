// Standalone unit tests for race-flavoured bot surnames (runtime/BotNames.h, runtime/BotNameData.h).
// Build & run:
//   g++ -std=c++17 -O1 -Wall -Wextra -I . tools/test_bot_surnames_policy.cpp -o /tmp/test_bot_surnames_policy
//   /tmp/test_bot_surnames_policy [--samples]
#include "../runtime/BotNames.h"
#include "../runtime/BotNameData.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace TortoiseBots;

namespace {

struct Rng
{
    std::mt19937 gen;
    explicit Rng(uint32_t seed = 517) : gen(seed) {}
    uint32_t operator()(uint32_t lo, uint32_t hi)
    {
        return std::uniform_int_distribution<uint32_t>(lo, hi)(gen);
    }
};

BotNamePools BuiltIn()
{
    BotNamePools pools;
    std::string text;
    for (char const* section : kBotNameData)
        text += section;
    assert(pools.Parse(text) > 2000);
    return pools;
}

bool ValidSurname(std::string const& s)
{
    if (s.size() < 2 || s.size() > kBotSurnameMaxLength || s.size() > kBotSurnameCoreMaxLength)
        return false;
    if (s[0] < 'A' || s[0] > 'Z')
        return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (s[i] < 'a' || s[i] > 'z')
            return false;
    return NormalizeBotSurname(s) == s && !IsExcludedBotSurname(s) && !IsUnfortunateBotName(s);
}

void TestNormalizeAndExclusion()
{
    assert(NormalizeBotSurname("highBOUGH") == "Highbough");
    assert(NormalizeBotSurname("Skullsplitter") == "Skullsplitter");
    assert(NormalizeBotSurname("A").empty());
    assert(NormalizeBotSurname("Seventeenletterss").empty());
    assert(NormalizeBotSurname("High-bough").empty());
    assert(NormalizeBotSurname("High bough").empty());
    assert(NormalizeBotSurname("High2").empty());

    char const* const loreExcluded[] = {
        "Bronzebeard", "Proudmoore", "Windrunner", "Sunstrider", "Bloodhoof",
        "Hellscream", "Shadowsong", "Whisperwind", "Ravencrest", "Runetotem",
        "Stormrage", "Wrynn", "Menethil", "Doomhammer", "Grimtotem", "Highmountain"
    };
    for (char const* name : loreExcluded)
        assert(IsExcludedBotSurname(name));
    assert(!IsExcludedBotSurname("Highbough"));
    assert(!IsExcludedBotSurname("Gembreaker"));
    assert(!IsExcludedBotSurname("Galewhisper"));
}

void TestExclusionRejectedInGenerator()
{
    BotNamePools pools;
    pools.Parse(
        "[surname:dwarf]\nBronzebeard\n"
        "[surname:dwarf:start]\nBronze\n"
        "[surname:dwarf:end]\nbeard\n");
    Rng rng(42);
    for (int i = 0; i < 20; ++i)
        assert(pools.GenerateSurname(3, rng, 0).empty());

    pools.Parse("[surname:dwarf]\nStonehammer\n");
    for (int i = 0; i < 20; ++i)
        assert(pools.GenerateSurname(3, rng, 0) == "Stonehammer");
}

void TestAllRacesAndPools()
{
    BotNamePools pools = BuiltIn();
    uint8_t const races[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 95, 96 };
    Rng rng(517);

    // Every race must have whole surnames plus start/end parts, and generate valid distinct surnames.
    for (uint8_t race : races)
    {
        std::string key = BotNameRaceKey(race);
        assert(!key.empty());
        assert(pools.Words("surname:" + key).size() >= 25);
        assert(pools.Words("surname:" + key + ":start").size() >= 18);
        assert(pools.Words("surname:" + key + ":end").size() >= 18);

        std::set<std::string> seen;
        for (int i = 0; i < 200; ++i)
        {
            std::string s = pools.GenerateSurname(race, rng, 0);
            assert(ValidSurname(s));
            seen.insert(s);
        }
        assert(seen.size() >= 40);
    }

    // Orc (2) and Troll (8) allow empty surnames when orcTrollNoSurnamePct > 0.
    for (uint8_t race : { uint8_t(2), uint8_t(8) })
    {
        int emptyCount = 0;
        int nonEmptyCount = 0;
        for (int i = 0; i < 300; ++i)
        {
            std::string s = pools.GenerateSurname(race, rng, kBotOrcTrollNoSurnamePct);
            if (s.empty())
                ++emptyCount;
            else
            {
                assert(ValidSurname(s));
                ++nonEmptyCount;
            }
        }
        assert(emptyCount > 40 && nonEmptyCount > 100);
        assert(pools.GenerateSurname(race, rng, 100).empty());
    }

    // Non-orc/troll races always get a surname even when orcTrollNoSurnamePct == 100.
    for (uint8_t race : { uint8_t(1), uint8_t(3), uint8_t(4), uint8_t(5), uint8_t(6), uint8_t(7), uint8_t(9), uint8_t(10), uint8_t(95), uint8_t(96) })
        assert(ValidSurname(pools.GenerateSurname(race, rng, 100)));
}

void TestDeterministicWithFixedRng()
{
    BotNamePools pools = BuiltIn();
    uint8_t const races[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 95, 96 };
    Rng rngA(98765);
    Rng rngB(98765);
    for (uint8_t race : races)
    {
        for (int i = 0; i < 25; ++i)
            assert(pools.GenerateSurname(race, rngA) == pools.GenerateSurname(race, rngB));
    }
}

void PrintSamples()
{
    BotNamePools pools = BuiltIn();
    Rng rng(517);
    uint32_t const weights[NAME_STYLE_COUNT] = { 100, 0, 0 };
    struct RaceEntry { uint8_t id; char const* label; uint8_t cls; };
    RaceEntry const races[] = {
        { 1, "human", 1 },
        { 3, "dwarf", 1 },
        { 7, "gnome", 8 },
        { 4, "nightelf", 11 },
        { 10, "highelf", 2 },
        { 95, "skyborne(95)", 8 },
        { 6, "tauren", 1 },
        { 2, "orc", 1 },
        { 8, "troll", 3 },
        { 5, "undead", 9 },
        { 9, "goblin", 4 },
    };
    for (RaceEntry const& r : races)
    {
        std::printf("%s:", r.label);
        for (int i = 0; i < 10; ++i)
        {
            std::string first;
            while (first.empty())
                first = pools.Generate(r.id, r.cls, uint8_t(i & 1), weights, rng);
            std::string last = pools.GenerateSurname(r.id, rng);
            if (last.empty())
                std::printf(" %s", first.c_str());
            else
                std::printf(" %s %s", first.c_str(), last.c_str());
            if (i < 9)
                std::printf(",");
        }
        std::printf("\n");
    }
}

} // namespace

int main(int argc, char** argv)
{
    TestNormalizeAndExclusion();
    TestExclusionRejectedInGenerator();
    TestAllRacesAndPools();
    TestDeterministicWithFixedRng();
    if (argc > 1 && std::strcmp(argv[1], "--samples") == 0)
        PrintSamples();
    std::printf("test_bot_surnames_policy: OK\n");
    return 0;
}
