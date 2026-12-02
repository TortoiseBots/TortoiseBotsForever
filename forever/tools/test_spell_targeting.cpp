// Standalone check of host/TbSpellTargetingPure.h: which side of the cast gate a spell may be aimed at. No game types.
//   cd <worktree> && g++ -std=c++17 -I. forever/tools/test_spell_targeting.cpp -o /tmp/test_spell_targeting && /tmp/test_spell_targeting
#include "forever/src/host/TbSpellTargetingPure.h"

#include <cstdint>
#include <cstdio>

using TortoiseBots::spelltarget::TargetsEnemy;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool ok, char const* what)
{
    ++checks;
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void VictoryRushIsHarmful()
{
    // The core reports 402927 positive (it heals the warrior) and the gate then
    // answered SPELL_FAILED_TARGET_ENEMY on every mob: the override must say
    // "enemy" whatever the core says, because the row is only ever aimed at one.
    Check(TargetsEnemy(402927, true), "Victory Rush is an enemy spell though the core calls it positive");
    Check(TargetsEnemy(402927, false), "Victory Rush is an enemy spell if the core ever flips its answer");
}

void SwiftJudgementIsHarmful()
{
    // 1310994 is one SCRIPT_EFFECT on an enemy target; the core has no harmful
    // effect to read, reports it positive, and the Protection row never became a
    // candidate. The override keeps the enemy target the spell is built for.
    Check(TargetsEnemy(1310994, true), "Swift Judgement is an enemy spell though the core calls it positive");
    Check(TargetsEnemy(1310994, false), "Swift Judgement is an enemy spell if the core ever flips its answer");
    Check(TargetsEnemy(20271, true), "Judgement is an enemy spell though the core calls it positive");
}

void ViperSelfBuffStaysFriendly()
{
    // 415423 is a self mana-regen aspect; the core reads it as harmful and the
    // gate refused every self cast with SPELL_FAILED_TARGET_FRIENDLY (136).
    // The override must say "friendly" whatever the core answers, because the
    // only target the spell is ever aimed at is the caster.
    Check(!TargetsEnemy(415423, false), "Aspect of the Viper is a self buff though the core calls it harmful");
    Check(!TargetsEnemy(415423, true), "Aspect of the Viper stays friendly if the core ever flips its answer");
}

void PositiveSpellStaysOffEnemies()
{
    // The guard the override must not break: a truly positive spell is still
    // refused on an enemy. Battle Shout (6673) and Heal (133) stand for the
    // whole buff/heal family the gate protects.
    Check(!TargetsEnemy(6673, true), "Battle Shout stays friendly");
    Check(!TargetsEnemy(133, true), "Heal stays friendly");
}

void HarmfulSpellStaysOnEnemies()
{
    // A spell the core already calls harmful keeps that answer, so the list
    // cannot accidentally turn an attack into a self buff.
    Check(TargetsEnemy(78, false), "Heroic Strike stays harmful");
    Check(!TargetsEnemy(78, true), "an unlisted spell keeps the core's answer");
}
}

int main()
{
    VictoryRushIsHarmful();
    SwiftJudgementIsHarmful();
    ViperSelfBuffStaysFriendly();
    PositiveSpellStaysOffEnemies();
    HarmfulSpellStaysOnEnemies();

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
