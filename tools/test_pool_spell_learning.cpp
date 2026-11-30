// Standalone tests for the three pool-bot spell lists in forever/src/host/TbAutoTrainPure.h:
// the level-gated class book table, the dropped-spell restore gate, and the admin extra-spell gate.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_pool_spell_learning.cpp -o /tmp/test_pool_spell_learning
//   /tmp/test_pool_spell_learning

#include "../forever/src/host/TbAutoTrainPure.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace A = tbhost::autotrain;

static int g_checks = 0;

#define CHECK(cond) do { \
    ++g_checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static void TestBookSpellTable()
{
    std::uint8_t const warrior = std::uint8_t(A::PlayerClass::Warrior);
    std::uint8_t const priest = std::uint8_t(A::PlayerClass::Priest);
    std::uint8_t const mage = std::uint8_t(A::PlayerClass::Mage);
    std::uint8_t const warlock = std::uint8_t(A::PlayerClass::Warlock);
    std::uint8_t const druid = std::uint8_t(A::PlayerClass::Druid);

    // The early gates are the reason the table is level-gated rather than one level-60 block.
    CHECK(A::BookSpellLevel(priest, 21562) == 48);   // Prayer of Fortitude rank 1
    CHECK(A::BookSpellLevel(warlock, 1122) == 50);   // Infernal
    CHECK(A::BookSpellLevel(druid, 21849) == 50);    // Gift of the Wild rank 1
    CHECK(A::BookSpellLevel(mage, 23028) == 56);     // Arcane Brilliance rank 1
    CHECK(A::BookSpellLevel(warrior, 25289) == 60);  // Battle Shout book rank
    CHECK(A::BookSpellLevel(warrior, 25958) == 60);  // creation-path Warrior book rank
    CHECK(A::BookSpellLevel(mage, 3723) == 60);      // creation-path Mage book rank

    // A spell from another class is not this class's book spell.
    CHECK(A::BookSpellLevel(warrior, 21562) == 0);
    CHECK(A::BookSpellLevel(priest, 999999) == 0);

    // Every row has a real class, a level between 1 and 60, and a spell id in the classic range.
    for (A::BookSpell const& row : A::kBookSpells)
    {
        CHECK(row.playerClass >= 1 && row.playerClass <= 11);
        CHECK(row.level >= 1 && row.level <= 60);
        CHECK(row.spellId > 0 && row.spellId < A::kClassicSpellIdEnd);
    }
}

static void TestBookSpellLearning()
{
    // Learn only when the bot reached the row's level and does not already know it.
    CHECK(A::ShouldLearnBookSpell(48, 48, false));
    CHECK(A::ShouldLearnBookSpell(48, 60, false));
    CHECK(!A::ShouldLearnBookSpell(48, 47, false));
    CHECK(!A::ShouldLearnBookSpell(60, 60, true));
}

static void TestDroppedSpellRestoreGate()
{
    // The setting on restores a lost book spell on any event.
    CHECK(A::ShouldRestoreDroppedSpells(true, A::SpellEvent::Login, true));

    // Off: a fresh class book (nothing known yet) is still seeded on login.
    CHECK(A::ShouldRestoreDroppedSpells(false, A::SpellEvent::Login, false));
    // Off and some book spells already known: a respec loss is left alone.
    CHECK(!A::ShouldRestoreDroppedSpells(false, A::SpellEvent::Login, true));

    // A level-up and the explicit train command always teach the new level's book spells.
    CHECK(A::ShouldRestoreDroppedSpells(false, A::SpellEvent::LevelUp, true));
    CHECK(A::ShouldRestoreDroppedSpells(false, A::SpellEvent::Command, true));
}

static void TestAdminExtraSpellGate()
{
    // Pool bots learn every listed spell the core resolves, whether or not the dropped-spell setting is on.
    CHECK(A::ShouldLearnExtraSpell(true, true, false));
    CHECK(!A::ShouldLearnExtraSpell(true, false, false));   // unknown id
    CHECK(!A::ShouldLearnExtraSpell(true, true, true));     // already known
    CHECK(!A::ShouldLearnExtraSpell(false, true, false));   // hire or player alt
}

int main()
{
    TestBookSpellTable();
    TestBookSpellLearning();
    TestDroppedSpellRestoreGate();
    TestAdminExtraSpellGate();

    std::printf("pool spell learning: %d checks passed\n", g_checks);
    return 0;
}
