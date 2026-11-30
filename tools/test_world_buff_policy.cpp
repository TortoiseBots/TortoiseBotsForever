// Standalone test for the AiPlayerbot.WorldBuff parser and gate decision
// (ai/playerbot/WorldBuffPolicy.h): the key grammar TortoiseBots used, the
// malformed-line answer the loader logs and ignores, and the faction, class,
// spec, level and game-event gates.
//
//   g++ -std=c++17 -Wall -Wextra tools/test_world_buff_policy.cpp -o /tmp/test_world_buff_policy

#include "../ai/playerbot/WorldBuffPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace ai::worldbuff;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static bool Parses(std::string const& suffix, std::string const& value, std::vector<Entry>& entries)
{
    std::string error;
    bool const ok = ParseLine(suffix, value, entries, error);
    CHECK(ok == error.empty());
    return ok;
}

static bool Refuses(std::string const& suffix, std::string const& value)
{
    std::vector<Entry> entries(1);
    std::string error;
    bool const ok = ParseLine(suffix, value, entries, error);
    CHECK(!ok);
    CHECK(!error.empty());
    CHECK(entries.empty());
    return true;
}

int main()
{
    std::vector<Entry> entries;

    // Valid: no field is every bot, and the six fields land in the documented slots.
    CHECK(Parses("", "22888", entries));
    CHECK(entries.size() == 1);
    CHECK(entries[0].spellId == 22888);
    CHECK(entries[0].factionId == 0 && entries[0].classId == 0 && entries[0].specId == 0);
    CHECK(entries[0].minLevel == 0 && entries[0].maxLevel == 0 && entries[0].eventId == 0);

    CHECK(Parses(".2", "16609", entries));
    CHECK(entries.size() == 1 && entries[0].factionId == 2 && entries[0].classId == 0);

    CHECK(Parses(".0.9.0.1.10", "18149,3436", entries));
    CHECK(entries.size() == 2);
    CHECK(entries[0].spellId == 18149 && entries[1].spellId == 3436);
    CHECK(entries[0].classId == 9 && entries[0].minLevel == 1 && entries[0].maxLevel == 10);

    CHECK(Parses(".1.4.0.60", "12566,11305,2379", entries));
    CHECK(entries.size() == 3);
    CHECK(entries[2].spellId == 2379 && entries[2].factionId == 1 && entries[2].classId == 4 && entries[2].minLevel == 60);

    CHECK(Parses(".0.0.0.0.0.4", "23768", entries));
    CHECK(entries.size() == 1 && entries[0].eventId == 4);

    // Spaces around spell ids are accepted; repeated ids collapse within a line.
    CHECK(Parses("", " 1 , 1 , 2 ,\t3 ", entries));
    CHECK(entries.size() == 3);
    CHECK(entries[0].spellId == 1 && entries[1].spellId == 2 && entries[2].spellId == 3);

    // A repeated key line is a second parse; both lines are kept so their gates
    // can differ or overlap (the action casts whatever is still missing).
    std::vector<Entry> first;
    CHECK(Parses(".1", "5", first));
    std::vector<Entry> second;
    CHECK(Parses(".2", "5", second));
    CHECK(first.size() == 1 && second.size() == 1);

    // Malformed: bad key fields, too many fields, a trailing dot and empty/non-numeric spell lists.
    CHECK(Refuses(".x", "1"));
    CHECK(Refuses(".1.x", "1"));
    CHECK(Refuses(".1.2.3.4.5.6.7", "1"));
    CHECK(Refuses(".", "1"));
    CHECK(Refuses("..", "1"));
    CHECK(Refuses(".-1", "1"));
    CHECK(Refuses(".4294967296", "1"));
    CHECK(Refuses("", ""));
    CHECK(Refuses("", "1,,abc"));
    CHECK(Refuses("", "0"));
    CHECK(Refuses("", "4294967296"));

    // Gates: absent and 0 never gate.
    Bot bot;
    bot.factionId = 1;
    bot.classId = 1;
    bot.specId = 1;
    bot.level = 40;
    Entry entry;
    entry.spellId = 42;

    CHECK(GatesPass(entry, bot, false));
    CHECK(GatesPass(entry, bot, true));

    entry.factionId = 2;
    CHECK(!GatesPass(entry, bot, true));
    entry.factionId = 1;
    CHECK(GatesPass(entry, bot, true));

    entry.classId = 2;
    CHECK(!GatesPass(entry, bot, true));
    entry.classId = 1;
    CHECK(GatesPass(entry, bot, true));

    entry.specId = 2;
    CHECK(!GatesPass(entry, bot, true));
    entry.specId = 1;
    CHECK(GatesPass(entry, bot, true));

    entry.minLevel = 41;
    CHECK(!GatesPass(entry, bot, true));
    entry.minLevel = 40;
    CHECK(GatesPass(entry, bot, true));

    entry.maxLevel = 39;
    CHECK(!GatesPass(entry, bot, true));
    entry.maxLevel = 40;
    CHECK(GatesPass(entry, bot, true));

    entry.eventId = 4;
    CHECK(!GatesPass(entry, bot, false));
    CHECK(GatesPass(entry, bot, true));

    // The need list: configuration order, every gate applied, already-carried auras skipped.
    std::vector<Entry> configured;
    Entry wrongFaction;
    wrongFaction.spellId = 100;
    wrongFaction.factionId = 2;
    configured.push_back(wrongFaction);

    Entry inBand;
    inBand.spellId = 101;
    inBand.minLevel = 40;
    configured.push_back(inBand);

    Entry carried;
    carried.spellId = 102;
    configured.push_back(carried);

    Entry faire;
    faire.spellId = 103;
    faire.eventId = 4;
    configured.push_back(faire);

    Bot const allianceWarrior = bot;
    std::vector<uint32_t> missing = MissingBuffs(
        configured, allianceWarrior,
        [](uint32_t) { return false; },
        [](uint32_t spellId) { return spellId == 102; });
    CHECK(missing.size() == 1 && missing[0] == 101);

    // No configured line: nothing is asked for.
    std::vector<Entry> const none;
    CHECK(MissingBuffs(none, allianceWarrior, [](uint32_t) { return true; }, [](uint32_t) { return false; }).empty());

    missing = MissingBuffs(
        configured, allianceWarrior,
        [](uint32_t eventId) { return eventId == 4; },
        [](uint32_t spellId) { return spellId == 102; });
    CHECK(missing.size() == 2 && missing[0] == 101 && missing[1] == 103);

    // A bot with nothing carried gets every allowed aura.
    missing = MissingBuffs(
        configured, allianceWarrior,
        [](uint32_t) { return false; },
        [](uint32_t) { return false; });
    CHECK(missing.size() == 2 && missing[0] == 101 && missing[1] == 102);

    // An ineligible bot's level keeps it out of the banded line.
    Bot low = allianceWarrior;
    low.level = 39;
    missing = MissingBuffs(
        configured, low,
        [](uint32_t) { return false; },
        [](uint32_t spellId) { return spellId == 102; });
    CHECK(missing.empty());

    std::printf("world buff policy: %d checks passed\n", checks);
    return 0;
}
